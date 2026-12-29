#include "RmtTxBackend.h"

#include <Arduino.h>
#include <driver/rmt_tx.h>
#include <esp_heap_caps.h>
#include <soc/soc_caps.h>
#include <limits.h>
#include <new>
#include <string.h>

#ifndef MATRIX_RMT_MEM_BLOCK_SYMBOLS
#define MATRIX_RMT_MEM_BLOCK_SYMBOLS 128
#endif

namespace
{
constexpr uint32_t ResolutionHz = 40000000;
constexpr size_t MemorySymbols = MATRIX_RMT_MEM_BLOCK_SYMBOLS;
constexpr uint32_t TransactionTimeoutMs = 100;
constexpr uint32_t ErrorLogIntervalMs = 1000;
constexpr uint32_t InternalMemory = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;

static_assert(MemorySymbols >= SOC_RMT_MEM_WORDS_PER_CHANNEL &&
              MemorySymbols % SOC_RMT_MEM_WORDS_PER_CHANNEL == 0 &&
              MemorySymbols <= SOC_RMT_CHANNELS_PER_GROUP * SOC_RMT_MEM_WORDS_PER_CHANNEL,
              "RMT TX requires a whole number of available hardware memory blocks");

struct CompositeEncoder
{
    rmt_encoder_t base{};
    rmt_encoder_handle_t bytes = nullptr;
    rmt_encoder_handle_t copy = nullptr;
    rmt_symbol_word_t resetSymbol{};
    bool resetPhase = false;

    static size_t IRAM_ATTR encode(rmt_encoder_t* base, rmt_channel_handle_t channel,
                                   const void* data, size_t size, rmt_encode_state_t* result)
    {
        auto& self = *reinterpret_cast<CompositeEncoder*>(base);
        size_t written = 0;
        rmt_encode_state_t phase = RMT_ENCODING_RESET;
        if (!self.resetPhase)
        {
            written = self.bytes->encode(self.bytes, channel, data, size, &phase);
            self.resetPhase = (phase & RMT_ENCODING_COMPLETE) != 0;
            if ((phase & RMT_ENCODING_MEM_FULL) || !self.resetPhase)
            {
                *result = static_cast<rmt_encode_state_t>(phase & RMT_ENCODING_MEM_FULL);
                return written;
            }
        }

        phase = RMT_ENCODING_RESET;
        written += self.copy->encode(self.copy, channel, &self.resetSymbol,
                                     sizeof(self.resetSymbol), &phase);
        if (phase & RMT_ENCODING_COMPLETE)
            self.resetPhase = false;
        *result = static_cast<rmt_encode_state_t>(
            phase & (RMT_ENCODING_COMPLETE | RMT_ENCODING_MEM_FULL));
        return written;
    }

    static esp_err_t IRAM_ATTR reset(rmt_encoder_t* base)
    {
        auto& self = *reinterpret_cast<CompositeEncoder*>(base);
        self.resetPhase = false;
        const esp_err_t bytesResult = self.bytes->reset(self.bytes);
        const esp_err_t copyResult = self.copy->reset(self.copy);
        return bytesResult == ESP_OK ? copyResult : bytesResult;
    }
};
}

struct RmtTxBackend::State
{
    CompositeEncoder encoder;
    rmt_channel_handle_t channel = nullptr;
    uint8_t* storage = nullptr;
    uint8_t* staged = nullptr;
    uint8_t* active = nullptr;
    size_t capacity = 0;
    size_t pendingLength = 0;
    size_t activeLength = 0;
    uint32_t pendingMilliwatts = 0;
    uint32_t activeMilliwatts = 0;
    CompletionHandler onCompletion = nullptr;
    void* completionContext = nullptr;
    BaseType_t allocationCore = 0;
    uint32_t transactionStartedMs = 0;
    Status status = Status::Faulted;
    bool initialized = false;
    bool enabled = false;
    bool lastPayloadValid = false;
    bool pendingForce = false;

    portMUX_TYPE completionLock = portMUX_INITIALIZER_UNLOCKED;
    bool armed = false;
    bool done = false;
    size_t reportedSymbols = 0;

    static bool IRAM_ATTR onDone(rmt_channel_handle_t, const rmt_tx_done_event_data_t* event,
                                void* context)
    {
        auto& self = *static_cast<State*>(context);
        portENTER_CRITICAL_ISR(&self.completionLock);
        if (self.armed)
        {
            self.reportedSymbols = event->num_symbols;
            self.done = true;
            self.armed = false;
        }
        portEXIT_CRITICAL_ISR(&self.completionLock);
        return false;
    }
};

RmtTxBackend::~RmtTxBackend()
{
    // If quiescence or cleanup fails, preserve the callback context and buffers.
    shutdown(0);
}

bool RmtTxBackend::begin(int gpio, size_t payloadCapacity,
                         CompletionHandler onCompletion, void* context)
{
    const bool validOutput = gpio >= 0 && gpio < SOC_GPIO_PIN_COUNT &&
                             (SOC_GPIO_VALID_OUTPUT_GPIO_MASK & (UINT64_C(1) << gpio));
    if (_state || !validOutput || payloadCapacity == 0 || payloadCapacity > (SIZE_MAX - 2) / 8)
    {
        logError("begin arguments or state", ESP_ERR_INVALID_ARG);
        return false;
    }

    void* memory = heap_caps_malloc(sizeof(State), InternalMemory);
    if (!memory)
    {
        logError("allocate state", ESP_ERR_NO_MEM);
        return false;
    }
    auto& self = *(_state = new (memory) State{});
    self.onCompletion = onCompletion;
    self.completionContext = context;
    self.allocationCore = xPortGetCoreID();
    self.capacity = payloadCapacity;
    self.storage = static_cast<uint8_t*>(heap_caps_malloc(2 * payloadCapacity, InternalMemory));
    if (!self.storage)
    {
        logError("allocate payloads", ESP_ERR_NO_MEM);
        releaseResources();
        return false;
    }
    self.staged = self.storage;
    self.active = self.storage + payloadCapacity;

    self.encoder.base.encode = CompositeEncoder::encode;
    self.encoder.base.reset = CompositeEncoder::reset;
    self.encoder.resetSymbol.duration0 = 1000;
    self.encoder.resetSymbol.duration1 = 1000;

    rmt_bytes_encoder_config_t bytesConfig{};
    bytesConfig.bit0.level0 = 1;
    bytesConfig.bit0.duration0 = 16;
    bytesConfig.bit0.duration1 = 34;
    bytesConfig.bit1.level0 = 1;
    bytesConfig.bit1.duration0 = 32;
    bytesConfig.bit1.duration1 = 18;
    bytesConfig.flags.msb_first = true;

    rmt_tx_channel_config_t channelConfig{};
    channelConfig.gpio_num = static_cast<gpio_num_t>(gpio);
    channelConfig.clk_src = RMT_CLK_SRC_APB;
    channelConfig.resolution_hz = ResolutionHz;
    channelConfig.mem_block_symbols = MemorySymbols;
    channelConfig.trans_queue_depth = 1;

    const auto initStep = [this](const char* operation, esp_err_t result) {
        if (result == ESP_OK)
            return true;
        logError(operation, result);
        releaseResources();
        return false;
    };
    const rmt_copy_encoder_config_t copyConfig{};
    rmt_tx_event_callbacks_t callbacks{};
    callbacks.on_trans_done = State::onDone;
    if (!initStep("create bytes encoder", rmt_new_bytes_encoder(&bytesConfig, &self.encoder.bytes)) ||
        !initStep("create copy encoder", rmt_new_copy_encoder(&copyConfig, &self.encoder.copy)) ||
        !initStep("create TX channel", rmt_new_tx_channel(&channelConfig, &self.channel)) ||
        !initStep("register TX callback", rmt_tx_register_event_callbacks(self.channel, &callbacks, &self)) ||
        !initStep("enable TX channel", rmt_enable(self.channel)))
        return false;

    self.enabled = true;
    self.initialized = true;
    self.status = Status::Idle;
    Serial.printf("[RMT TX] GPIO=%d core=%d resolution=%lu symbols=%u capacity=%u\r\n",
                  gpio, static_cast<int>(self.allocationCore), static_cast<unsigned long>(ResolutionHz),
                  static_cast<unsigned>(MemorySymbols), static_cast<unsigned>(payloadCapacity));
    return true;
}

RmtTxBackend::SubmitResult RmtTxBackend::submit(const uint8_t* payload, size_t length, bool force)
{
    bool attempted = false;
    auto* staged = stagingBuffer();
    if (!staged)
        return submitStaged(length, force, attempted);
    if (!payload || length == 0 || length > _state->capacity)
    {
        ++_diagnostics.failed;
        logError("payload", ESP_ERR_INVALID_ARG);
        return SubmitResult::Failed;
    }

    memcpy(staged, payload, length);
    return submitStaged(length, force, attempted);
}

uint8_t* RmtTxBackend::stagingBuffer()
{
    // An SDK submission error can leave ownership of the submitted address
    // uncertain. Keep that staging buffer untouched until explicit recovery.
    return _state && (_state->status == Status::Idle || _state->status == Status::Busy)
        ? _state->staged : nullptr;
}

RmtTxBackend::SubmitResult RmtTxBackend::submitStaged(size_t length, bool force, bool& attempted,
                                                     uint32_t milliwatts)
{
    attempted = false;
    if (!_state)
        return SubmitResult::Failed;
    auto& self = *_state;
    if (self.status == Status::Faulted)
    {
        self.pendingForce |= force;
        return SubmitResult::Failed;
    }
    if (length == 0 || length > self.capacity)
    {
        self.pendingLength = 0;
        self.pendingForce |= force;
        ++_diagnostics.failed;
        logError("staged payload length", ESP_ERR_INVALID_ARG);
        return SubmitResult::Failed;
    }
    self.pendingLength = length;
    self.pendingMilliwatts = milliwatts;
    self.pendingForce |= force;
    return tryPending(attempted);
}

RmtTxBackend::SubmitResult RmtTxBackend::retryPending()
{
    bool attempted = false;
    return tryPending(attempted);
}

RmtTxBackend::SubmitResult RmtTxBackend::tryPending(bool& attempted)
{
    const Status status = poll();
    if (status == Status::Busy)
        return SubmitResult::Busy;
    if (status != Status::Idle || !_state->pendingLength)
        return SubmitResult::Failed;
    auto& self = *_state;
    if (!self.pendingForce && self.lastPayloadValid && self.pendingLength == self.activeLength &&
        memcmp(self.staged, self.active, self.pendingLength) == 0)
    {
        self.pendingLength = 0;
        return SubmitResult::Unchanged;
    }

    self.status = Status::Busy;
    portENTER_CRITICAL(&self.completionLock);
    self.done = false;
    self.armed = true;
    portEXIT_CRITICAL(&self.completionLock);

    rmt_transmit_config_t config{};
    config.flags.queue_nonblocking = true;
    self.transactionStartedMs = millis();
    attempted = true;
    const esp_err_t result = rmt_transmit(self.channel, &self.encoder.base,
                                          self.staged, self.pendingLength, &config);
    if (result != ESP_OK)
    {
        failTransaction("submit", result);
        return SubmitResult::Failed;
    }

    uint8_t* previous = self.active;
    self.active = self.staged;
    self.staged = previous;
    self.activeLength = self.pendingLength;
    self.activeMilliwatts = self.pendingMilliwatts;
    self.pendingLength = 0;
    self.pendingForce = false;
    self.lastPayloadValid = false;
    ++_diagnostics.accepted;
    return SubmitResult::Accepted;
}

RmtTxBackend::Status RmtTxBackend::poll()
{
    if (!_state)
        return Status::Uninitialized;
    auto& self = *_state;
    if (self.status != Status::Busy)
        return self.status;

    // Sample time before taking the completion snapshot. At expiration, an
    // already observable completion still gets a chance to retire.
    const uint32_t observedAtMs = millis();
    portENTER_CRITICAL(&self.completionLock);
    const bool done = self.done;
    const size_t symbols = self.reportedSymbols;
    portEXIT_CRITICAL(&self.completionLock);
    if (done)
    {
        const esp_err_t result = rmt_tx_wait_all_done(self.channel, 0);
        _diagnostics.lastSymbolCount = symbols;
        if (result != ESP_ERR_TIMEOUT)
        {
            if (result != ESP_OK)
                failTransaction("retire TX", result);
            else if (symbols != self.activeLength * 8 + 2)
                failTransaction("unexpected TX symbol count", ESP_ERR_INVALID_SIZE);
            else
            {
                self.lastPayloadValid = true;
                self.transactionStartedMs = 0;
                self.status = Status::Idle;
                ++_diagnostics.completed;
                if (self.onCompletion)
                    self.onCompletion(self.completionContext, self.activeMilliwatts);
            }
            return self.status;
        }
    }

    if (observedAtMs - self.transactionStartedMs >= TransactionTimeoutMs)
        failTransaction("TX transaction deadline (100 ms)", ESP_ERR_TIMEOUT, true, true);
    return self.status;
}

bool RmtTxBackend::waitForCompletion(uint32_t timeoutMs)
{
    const Status status = poll();
    if (status != Status::Busy)
        return status == Status::Idle;
    const int drainResult = drain(timeoutMs);
    if (drainResult != ESP_OK)
    {
        failTransaction("wait for completion", ESP_FAIL, false, drainResult == ESP_ERR_TIMEOUT);
        return false;
    }
    if (poll() == Status::Idle)
        return true;
    if (_state->status == Status::Busy)
        failTransaction("missing TX completion", ESP_ERR_INVALID_STATE);
    return false;
}

int RmtTxBackend::drain(uint32_t timeoutMs)
{
    if (timeoutMs > INT_MAX)
    {
        logError("timeout", ESP_ERR_INVALID_ARG);
        return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t result = rmt_tx_wait_all_done(_state->channel, static_cast<int>(timeoutMs));
    if (result != ESP_OK)
        logError("drain TX", result);
    return result;
}

bool RmtTxBackend::recover(uint32_t timeoutMs)
{
    if (!_state || !_state->initialized || _state->status != Status::Faulted ||
        xPortGetCoreID() != _state->allocationCore)
        return false;
    auto& self = *_state;
    if (self.enabled)
    {
        if (drain(timeoutMs) != ESP_OK)
            return false;
        const esp_err_t result = rmt_disable(self.channel);
        if (result != ESP_OK)
        {
            logError("disable for recovery", result);
            return false;
        }
        self.enabled = false;
    }

    portENTER_CRITICAL(&self.completionLock);
    self.armed = false;
    if (self.done)
        _diagnostics.lastSymbolCount = self.reportedSymbols;
    self.done = false;
    portEXIT_CRITICAL(&self.completionLock);
    const esp_err_t resetResult = rmt_encoder_reset(&self.encoder.base);
    if (resetResult != ESP_OK)
    {
        logError("reset encoder", resetResult);
        return false;
    }
    const esp_err_t enableResult = rmt_enable(self.channel);
    if (enableResult != ESP_OK)
    {
        logError("enable after recovery", enableResult);
        return false;
    }
    self.enabled = true;
    self.lastPayloadValid = false;
    self.transactionStartedMs = 0;
    self.status = Status::Idle;
    return true;
}

bool RmtTxBackend::shutdown(uint32_t timeoutMs)
{
    if (!_state)
        return true;
    auto& self = *_state;
    if (xPortGetCoreID() != self.allocationCore)
    {
        logError("shutdown on different core", ESP_ERR_INVALID_STATE);
        return false;
    }
    if (self.enabled)
    {
        if (drain(timeoutMs) != ESP_OK)
        {
            self.status = Status::Faulted;
            return false;
        }
        const esp_err_t result = rmt_disable(self.channel);
        if (result != ESP_OK)
        {
            logError("disable for shutdown", result);
            self.status = Status::Faulted;
            return false;
        }
        self.enabled = false;
    }
    self.initialized = false;
    self.transactionStartedMs = 0;
    self.status = Status::Faulted;
    return releaseResources();
}

RmtTxBackend::Diagnostics RmtTxBackend::diagnostics() const
{
    Diagnostics result = _diagnostics;
    if (_state)
    {
        portENTER_CRITICAL(&_state->completionLock);
        if (_state->done)
            result.lastSymbolCount = _state->reportedSymbols;
        portEXIT_CRITICAL(&_state->completionLock);
    }
    return result;
}

bool RmtTxBackend::releaseResources()
{
    auto& self = *_state;
    if (self.channel)
    {
        const esp_err_t result = rmt_del_channel(self.channel);
        if (result != ESP_OK)
        {
            logError("delete TX channel", result);
            return false;
        }
        self.channel = nullptr;
    }

    const auto deleteEncoder = [this](rmt_encoder_handle_t& encoder) {
        if (!encoder)
            return true;
        const esp_err_t result = rmt_del_encoder(encoder);
        if (result != ESP_OK)
        {
            logError("delete child encoder", result);
            return false;
        }
        encoder = nullptr;
        return true;
    };
    const bool bytesReleased = deleteEncoder(self.encoder.bytes);
    const bool copyReleased = deleteEncoder(self.encoder.copy);
    if (!bytesReleased || !copyReleased)
        return false;
    if (self.storage)
        heap_caps_free(self.storage);
    self.~State();
    heap_caps_free(_state);
    _state = nullptr;
    return true;
}

void RmtTxBackend::failTransaction(const char* operation, int error, bool reportImmediately,
                                   bool terminalTimeout)
{
    _state->status = Status::Faulted;
    ++_diagnostics.failed;
    if (terminalTimeout)
        ++_diagnostics.timedOut;
    logError(operation, error, reportImmediately);
}

void RmtTxBackend::logError(const char* operation, int error, bool reportImmediately)
{
    const uint32_t now = millis();
    if (!reportImmediately && _errorLogged && now - _lastErrorMs < ErrorLogIntervalMs)
        return;
    _errorLogged = true;
    _lastErrorMs = now;
    Serial.printf("[RMT TX] %s: %s (%d)\r\n", operation, esp_err_to_name(error), error);
}
