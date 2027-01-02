import { readEditorPreference, writeEditorPreference } from './library-preferences.js';

const toggle = document.querySelector('[data-theme-toggle]');
const icon = toggle.querySelector('use');

function setTheme(theme) {
  const dark = theme === 'dark';
  document.documentElement.dataset.theme = theme;
  toggle.setAttribute('aria-pressed', String(dark));
  toggle.title = dark ? toggle.dataset.darkAction : toggle.dataset.lightAction;
  icon.setAttribute('href', `/images/lucide/icons.svg#${dark ? 'moon' : 'sun'}`);
}

setTheme(readEditorPreference('theme') === 'dark' ? 'dark' : 'light');
toggle.onclick = () => {
  const theme = document.documentElement.dataset.theme === 'dark' ? 'light' : 'dark';
  setTheme(theme);
  writeEditorPreference('theme', theme);
};
