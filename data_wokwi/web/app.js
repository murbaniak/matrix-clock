'use strict';

const links = [...document.querySelectorAll('.navigation a')];
const pages = [...document.querySelectorAll('main > section')];
const navigationError = document.getElementById('navigation-error');

function showPage(focusHeading) {
  const hash = location.hash;
  if (hash === '#main') {
    document.getElementById('main').focus();
    return;
  }

  const requested = hash.slice(1) || 'dashboard';
  const page = pages.find(section => section.id === requested);
  const active = page || pages[0];
  navigationError.hidden = Boolean(page);
  for (const section of pages) section.hidden = section !== active;
  for (const link of links) {
    if (link.hash === '#' + active.id) link.setAttribute('aria-current', 'page');
    else link.removeAttribute('aria-current');
  }

  const heading = active.querySelector('h1');
  document.title = heading.textContent + ' | Matrix Clock';
  if (focusHeading) heading.focus();
}

window.addEventListener('hashchange', () => showPage(true));
showPage(false);
