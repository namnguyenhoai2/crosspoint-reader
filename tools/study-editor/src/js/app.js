import { appendChapter, findCards, parseCsv, planImport, readIndex } from './format.js';
import { Library } from './library.js';
import { recallDirectory, rememberDirectory } from './library-preferences.js';

const byId = (id) => document.getElementById(id);
const source = byId('source');
const files = byId('files');
const cards = byId('cards');
const deviceScreen = byId('device-screen');
const deviceViewport = byId('device-viewport');
const deviceKeys = [...deviceScreen.querySelectorAll('.device-keys button')];
const inputKeys = [...byId('device-input').querySelectorAll('button')];
const holdMs = 300;
const csv = byId('csv');
const fields = { id: 'ID', front: 'Front', back: 'Back', ipa: 'IPA', example: 'Example', image: 'JPEG Image' };
let book;
let library;
let savedDirectory;
const libraryPermission = { mode: 'readwrite' };
let activeFile;
let original;
let parsedCsv;
let preview;
let busy = false;
let cardList = [];
let showingBack = false;
let lastRating;
let zoom = 50;
let fitPreview = true;
const ratings = ['Again', 'Hard', 'Good', 'Easy'];

function report(message, error = false) {
  byId('status').textContent = message;
  byId('status').dataset.error = error;
}

async function run(action) {
  if (busy) return;
  busy = true;
  document.querySelector('main').inert = true;
  try {
    await action();
  } catch (error) {
    report(error.message, true);
  } finally {
    document.querySelector('main').inert = false;
    busy = false;
  }
}

function currentText() {
  if (source.value === (original ?? '').replace(/\r\n?/g, '\n')) return original ?? '';
  return original?.includes('\r\n') ? source.value.replace(/\n/g, '\r\n') : source.value;
}

function dirty() {
  return currentText() !== (original ?? '');
}

function canLeave() {
  return !dirty() || window.confirm('Discard unsaved changes?');
}

function option(label, value) {
  return new Option(label, value);
}

function updateBookButtons() {
  for (const button of byId('books').children) {
    button.setAttribute('aria-current', String(button.textContent === book));
  }
}

async function refresh(data) {
  data ??= { root: library?.name, books: library ? await library.books() : [] };
  byId('library').textContent = data.root ?? '';
  byId('create-tools').hidden = !data.root;
  const items = data.books.map((name) => {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = name;
    button.onclick = () => run(async () => {
      if (canLeave()) await openBook(name);
    });
    return button;
  });
  byId('books').replaceChildren(...items);
  updateBookButtons();
  return data;
}

function showLibraryStatus({ root, books }) {
  report(!root ? 'Choose a library folder to get started.' : books.length
    ? 'Choose a book or deck.' : 'Your library is empty. Create a book or deck, or copy a folder with an index.md file into the library.');
}
function showIndex(indexText) {
  const index = readIndex(indexText);
  byId('title').textContent = index.title;
  files.replaceChildren(option('Book Index · index.md', 'index.md'));
  for (const chapter of index.chapters) {
    const group = document.createElement('optgroup');
    group.label = chapter.title;
    const entries = [[chapter.src, index.deck ? 'Cards' : 'Reading'],
      [chapter.flashcards, 'Cards'], [chapter.quiz, 'Quiz']];
    for (const [file, label] of entries) {
      if (!file) continue;
      const item = option(`${label} · ${file}`, file);
      item.dataset.cards = String(label === 'Cards' || label === 'Reading');
      group.append(item);
    }
    files.append(group);
  }
  return index;
}

async function openBook(name) {
  const indexText = await library.read(`${name}/index.md`);
  if (indexText === null) throw new Error('The book index is missing.');
  const index = readIndex(indexText);
  const first = index.chapters[0].src;
  const text = await library.read(`${name}/${first}`);
  book = name;
  showIndex(indexText);
  showFile(first, text);
  updateBookButtons();
  byId('workspace').hidden = false;
}

function showFile(file, text, resetCard = true) {
  activeFile = file;
  original = text;
  source.value = text ?? '';
  files.value = file;
  byId('filename').textContent = file;
  byId('importer').hidden = files.selectedOptions[0]?.dataset.cards !== 'true';
  byId('chapter-tools').hidden = file !== 'index.md' || readIndex(text).deck;
  invalidatePreview();
  updateCards(resetCard);
  report(text === null ? 'This file is missing. Select Save File to create it.' : '');
}

function updateCards(reset = false) {
  const previous = reset ? undefined : cardList[Number(cards.value)];
  cardList = findCards(source.value);
  const selected = previous && (cardList.find(({ id, block }) => id === previous.id && block.index === previous.block.index) ??
    cardList.find(({ id }) => id && id === previous.id) ??
    cardList.find(({ block }) => source.selectionStart >= block.index && source.selectionStart <= block.index + block[0].length));
  byId('card-navigation').hidden = !cardList.length;
  byId('device-preview').hidden = !cardList.length;
  cards.replaceChildren(...cardList.map(({ id }, index) => option(id ?? '(missing ID)', index)));
  cards.value = String(selected ? cardList.indexOf(selected) : 0);
  if (!selected) {
    showingBack = false;
    lastRating = undefined;
    setPreviewOpen(true);
  }
  renderCard();
}

function renderCard() {
  const card = cardList[Number(cards.value)];
  if (!card) return;
  const block = card.block[0].replace(/\r\n/g, '\n');
  const section = (name) => block.match(new RegExp(`^<cp-${name}>[^\\S\\n]*\\n([\\s\\S]*?)^</cp-${name}>`, 'm'))?.[1].trim() ?? '';
  const side = showingBack ? 'back' : 'front';
  const attribute = (name) => card.block[3].match(new RegExp(`(?:^|\\s)${name}="([^"]*)"`))?.[1] ?? '';
  const ipa = showingBack ? attribute('ipa') : '';
  const exampleBlock = /^<cp-example>[^\S\n]*\n([\s\S]*?)^<\/cp-example>[^\S\n]*$/m;
  const body = section(side);
  const content = byId('device-content');
  byId('device-face').dataset.back = showingBack;
  byId('device-count').textContent = `${Number(cards.value) + 1} / ${cardList.length}`;
  byId('device-pos').textContent = showingBack ? attribute('pos') : '';
  content.setAttribute('aria-label', showingBack ? 'Back of card' : 'Front of card');
  content.replaceChildren();
  const paragraph = (value, className = '') => {
    const node = document.createElement('p');
    node.className = className;
    node.textContent = value;
    content.append(node);
  };
  let heading = true;
  const drawText = (text) => {
    for (const line of text.split('\n').filter((line) => line.trim())) {
      const image = line.trim().match(/^!\[([^\]]*)\]\(([^()]+\.jpe?g)\)$/i);
      if (image) {
        const node = document.createElement('img');
        node.alt = image[1] || 'Cannot open card image';
        content.append(node);
        const showAlt = () => {
          const label = document.createElement('p');
          label.textContent = node.alt;
          node.replaceWith(label);
        };
        library.image(book, image[2]).then((file) => {
          if (!node.isConnected) return;
          if (!file) {
            showAlt();
            return;
          }
          const url = URL.createObjectURL(file);
          node.onload = () => URL.revokeObjectURL(url);
          node.onerror = () => {
            URL.revokeObjectURL(url);
            showAlt();
          };
          node.src = url;
        }).catch(showAlt);
      } else {
        paragraph(line, heading ? 'device-heading' : '');
        if (heading && ipa) paragraph(ipa, 'device-ipa');
        heading = false;
      }
    }
  };
  const drawExample = (example) => {
    if (showingBack) content.append(document.createElement('hr'));
    for (const line of example.split('\n').filter((line) => line.trim())) paragraph(line, 'device-example');
  };
  const inlineExample = body.match(exampleBlock);
  if (inlineExample) {
    drawText(body.slice(0, inlineExample.index));
    drawExample(inlineExample[1]);
    drawText(body.slice(inlineExample.index + inlineExample[0].length));
  } else {
    drawText(body);
    const legacyExample = showingBack && !exampleBlock.test(section('front')) && section('example');
    if (legacyExample) drawExample(legacyExample);
  }
  if (heading && ipa) paragraph(ipa, 'device-ipa');
  if (showingBack && lastRating) paragraph(`Session only\nLast rating: ${lastRating}`, 'device-rating');
  const canRate = showingBack && !lastRating && Boolean(body);
  const previous = Number(cards.value) > 0;
  const next = Number(cards.value) < cardList.length - 1;
  byId('device-previous').disabled = !previous;
  byId('device-next').disabled = !next;
  const labels = canRate ? ratings : ['Back', 'Flip', previous ? 'Prev' : '', next ? 'Next' : ''];
  const actions = canRate ? ratings.map((rating) => () => {
    if (!movePreview(1)) {
      lastRating = rating;
      renderCard();
    }
  }) : [closePreview, flipPreview, () => movePreview(-1), () => movePreview(1)];
  for (const [index, button] of deviceKeys.entries()) {
    button.textContent = labels[index];
    button.disabled = !labels[index];
    button.onclick = actions[index];
  }
  for (const button of inputKeys) {
    const frontKey = deviceKeys[button.dataset.front];
    if (!frontKey) continue;
    button.disabled = frontKey.disabled;
    button.onclick = () => frontKey.click();
  }
}

function setPreviewOpen(open) {
  deviceViewport.hidden = !open;
  byId('device-input').hidden = !open;
  byId('open-card-preview').hidden = open;
}

function closePreview() {
  setPreviewOpen(false);
  cards.focus();
}

function flipPreview() {
  showingBack = !showingBack;
  renderCard();
}

function movePreview(step) {
  const next = Number(cards.value) + step;
  if (!cardList[next]) return false;
  cards.value = String(next);
  selectPreviewCard();
  return true;
}

function selectPreviewCard() {
  showingBack = false;
  lastRating = undefined;
  setPreviewOpen(true);
  renderCard();
}

function setZoom(value) {
  zoom = value;
  deviceScreen.style.zoom = `${zoom}%`;
  byId('zoom-level').textContent = `${zoom}%`;
  byId('zoom-fit').setAttribute('aria-pressed', fitPreview);
  byId('zoom-out').disabled = zoom <= 25;
  byId('zoom-in').disabled = zoom >= 200;
}

function fitDevice() {
  if (!fitPreview || !deviceViewport.clientWidth) return;
  // Reserve the viewport padding and fit the framebuffer on both axes.
  const width = (deviceViewport.clientWidth - 32) / 528;
  const height = (deviceViewport.clientHeight - 32) / 792;
  setZoom(Math.max(1, Math.floor(Math.min(width, height, 2) * 100)));
}

function stepZoom(direction) {
  const step = direction > 0 ? Math.floor(zoom / 25) + 1 : Math.ceil(zoom / 25) - 1;
  fitPreview = false;
  setZoom(Math.min(200, Math.max(25, step * 25)));
}

function invalidatePreview() {
  preview = null;
  byId('apply').disabled = true;
  byId('preview-table').replaceChildren();
  byId('import-status').textContent = '';
  byId('import-status').dataset.error = 'false';
}

function loadCsv(text) {
  invalidatePreview();
  parsedCsv = null;
  byId('mapping').replaceChildren();
  const delimiter = byId('delimiter').value;
  parsedCsv = parseCsv(text, delimiter === 'tab' ? '\t' : delimiter);
  for (const [key, label] of Object.entries(fields)) {
    const wrapper = document.createElement('label');
    const select = document.createElement('select');
    select.dataset.field = key;
    select.append(option('—', ''), ...parsedCsv.header.map((name, index) => option(name || `Column ${index + 1}`, index)));
    const column = parsedCsv.header.findIndex((name) => [key, label.toLowerCase()].includes(name.toLowerCase()));
    if (column >= 0) select.value = String(column);
    wrapper.append(label, select);
    byId('mapping').append(wrapper);
  }
  byId('import-status').textContent = `${parsedCsv.rows.length} data rows.`;
}

async function previewCsv() {
  if (!parsedCsv?.rows.length) throw new Error('Choose a CSV with at least one data row.');
  const mapping = Object.fromEntries([...byId('mapping').querySelectorAll('select')]
    .filter((select) => select.value !== '').map((select) => [select.dataset.field, Number(select.value)]));
  const plan = planImport(currentText(), parsedCsv.rows, mapping, byId('update').checked, () => crypto.randomUUID().replaceAll('-', ''));
  const images = plan.changes.filter(({ image }) => image).map(({ image, line }) => ({ image, line }));
  for (const { image, line } of images) {
    if (!await library.image(book, image)) throw new Error(`CSV line ${line}: JPEG image not found (${image}).`);
  }
  preview = plan;
  const table = document.createElement('table');
  const heading = table.createTHead().insertRow();
  for (const name of ['Row', 'ID', 'Front', 'Back', 'Action']) {
    const cell = document.createElement('th');
    cell.scope = 'col';
    cell.textContent = name;
    heading.append(cell);
  }
  const body = table.createTBody();
  for (const { line, id, front, back, action } of preview.changes.slice(0, 100)) {
    const row = body.insertRow();
    for (const value of [line, id, front, back, action]) row.insertCell().textContent = value;
  }
  byId('preview-table').replaceChildren(table);
  const counts = ['Add', 'Update', 'Skip'].map((label) =>
    `${label} ${preview.changes.filter(({ action }) => action === label).length}`);
  byId('import-status').textContent = counts.join(' · ') +
    (preview.changes.length > 100 ? ' · Showing the first 100 rows.' : '');
  byId('apply').disabled = preview.text === currentText();
}

const hideLibrary = byId('hide-library');
const showLibrary = byId('show-library');
hideLibrary.onclick = () => {
  byId('library-panel').hidden = true;
  showLibrary.hidden = false;
  showLibrary.focus();
};
showLibrary.onclick = () => {
  byId('library-panel').hidden = false;
  showLibrary.hidden = true;
  hideLibrary.focus();
};
async function openLibrary(next) {
  const data = { root: next.name, books: await next.books() };
  library = next;
  book = undefined;
  activeFile = undefined;
  original = null;
  source.value = '';
  csv.value = '';
  parsedCsv = null;
  byId('mapping').replaceChildren();
  invalidatePreview();
  byId('workspace').hidden = true;
  byId('save').textContent = library.directory ? 'Save File' : 'Download File';
  byId('refresh').disabled = !library.directory;
  showLibraryStatus(await refresh(data));
  if (!library.directory) report('Files are edited in this tab. Download each file and copy it into the matching book folder.');
}

const folderInput = byId('library-files');
const reconnect = byId('reconnect-library');
const canWriteFolder = typeof window.showDirectoryPicker === 'function';
reconnect.onclick = () => run(async () => {
  if (!savedDirectory || !canLeave()) return;
  if (await savedDirectory.requestPermission(libraryPermission) !== 'granted') {
    report('Access was not granted. Reconnect or choose a different folder.', true);
    return;
  }
  await openLibrary(new Library({ directory: savedDirectory }));
  reconnect.hidden = true;
});
byId('temporary-library').hidden = canWriteFolder;
byId('temporary-library').onclick = () => run(async () => {
  if (canLeave()) await openLibrary(new Library());
});
byId('refresh').disabled = true;
byId('refresh').onclick = () => run(refresh);
byId('browse').onclick = () => {
  if (busy || !canLeave()) return;
  if (!canWriteFolder) {
    folderInput.click();
    return;
  }
  return run(async () => {
    try {
      const directory = await window.showDirectoryPicker({ id: 'crosspoint-study', ...libraryPermission });
      await openLibrary(new Library({ directory }));
      savedDirectory = directory;
      reconnect.hidden = true;
      try {
        await rememberDirectory(directory);
      } catch {
        report('Library opened. This browser could not remember the folder for next time.');
      }
    } catch (error) {
      if (error.name !== 'AbortError') throw error;
    }
  });
};
folderInput.onchange = () => run(async () => {
  if (folderInput.files.length) await openLibrary(new Library({ files: [...folderInput.files] }));
  folderInput.value = '';
});
byId('create').onsubmit = (event) => {
  event.preventDefault();
  return run(async () => {
    if (!canLeave()) return;
    const data = new FormData(event.target);
    const id = data.get('id');
    await library.create(id, data.get('title'), data.get('kind') === 'deck');
    event.target.reset();
    await refresh();
    await openBook(id);
    report(library.directory ? 'Folder created.' : `Draft created. Download its index and chapter files into ${id}/.`);
  });
};
files.onchange = () => {
  const next = files.value;
  files.value = activeFile;
  return run(async () => {
    if (!canLeave()) return;
    const text = await library.read(`${book}/${next}`);
    showFile(next, text);
  });
};
cards.onchange = () => {
  const { block } = cardList[Number(cards.value)];
  selectPreviewCard();
  source.focus();
  source.setSelectionRange(block.index, block.index + block[0].length);
};
byId('device-back').onclick = closePreview;
byId('device-flip').onclick = flipPreview;
byId('device-previous').onclick = () => movePreview(-1);
byId('device-next').onclick = () => movePreview(1);
byId('open-card-preview').onclick = () => {
  selectPreviewCard();
  deviceViewport.focus();
};
byId('zoom-out').onclick = () => stepZoom(-1);
byId('zoom-in').onclick = () => stepZoom(1);
byId('zoom-fit').onclick = () => {
  fitPreview = true;
  fitDevice();
};
const edgeKeys = new Map();
for (const button of inputKeys.filter((key) => key.dataset.step)) {
  const step = Number(button.dataset.step);
  const holdAction = step < 0 ? closePreview : flipPreview;
  let active;
  let timer;
  const start = (input) => {
    if (active !== undefined) return false;
    active = input;
    timer = window.setTimeout(() => {
      timer = undefined;
      holdAction();
    }, holdMs);
    return true;
  };
  const finish = (input, released) => {
    if (active !== input) return;
    const tapped = timer !== undefined;
    window.clearTimeout(timer);
    timer = undefined;
    active = undefined;
    if (released && tapped) movePreview(step);
  };
  edgeKeys.set(button.dataset.key, { start, finish });
  button.onpointerdown = (event) => {
    if (event.button === 0 && start(event.pointerId)) button.setPointerCapture(event.pointerId);
  };
  button.onpointerup = (event) => finish(event.pointerId, true);
  button.onpointercancel = button.onlostpointercapture = (event) => finish(event.pointerId, false);
  button.onclick = (event) => {
    if (event.detail === 0) movePreview(step);
  };
  button.onkeydown = (event) => {
    if (event.key !== ' ' && event.key !== 'Enter') return;
    event.preventDefault();
    if (!event.repeat) start(event.key);
  };
  button.onkeyup = (event) => {
    if (event.key !== ' ' && event.key !== 'Enter') return;
    event.preventDefault();
    finish(event.key, true);
  };
  button.onblur = () => {
    finish(' ', false);
    finish('Enter', false);
  };
}
deviceViewport.onkeydown = (event) => {
  if (event.target !== deviceViewport || event.altKey || event.ctrlKey || event.metaKey) return;
  const key = inputKeys.find((button) => button.dataset.key === event.key);
  if (!key) return;
  event.preventDefault();
  if (event.repeat) return;
  const edge = edgeKeys.get(event.key);
  if (edge) edge.start(event.key);
  else key.click();
};
deviceViewport.onkeyup = (event) => edgeKeys.get(event.key)?.finish(event.key, true);
deviceViewport.onblur = () => {
  for (const [key, edge] of edgeKeys) edge.finish(key, false);
};
new ResizeObserver(fitDevice).observe(deviceViewport);
setZoom(zoom);
source.oninput = () => {
  invalidatePreview();
  updateCards();
};
byId('save').onclick = () => run(async () => {
  const text = currentText();
  await library.save(book, activeFile, text, original);
  if (activeFile === 'index.md') showIndex(text);
  showFile(activeFile, text, false);
  if (library.directory) {
    report('File saved.');
  } else {
    const url = URL.createObjectURL(new Blob([text], { type: 'text/markdown;charset=utf-8' }));
    const link = document.createElement('a');
    link.href = url;
    link.download = activeFile.split('/').at(-1);
    link.click();
    window.setTimeout(() => URL.revokeObjectURL(url), 1000);
    report(`Download started. Put the file at ${book}/${activeFile} in your library.`);
  }
});
byId('chapter').onsubmit = (event) => {
  event.preventDefault();
  return run(() => {
    const data = new FormData(event.target);
    source.value = appendChapter(currentText(), data.get('id'), data.get('title'));
    event.target.reset();
    report('Chapter added to the draft. Save the index, then open and save the chapter files.');
  });
};
csv.onchange = byId('delimiter').onchange = () => run(async () => {
  if (csv.files[0]) loadCsv(await csv.files[0].text());
});
byId('mapping').onchange = byId('update').onchange = invalidatePreview;
byId('preview').onclick = () => run(async () => {
  invalidatePreview();
  try {
    await previewCsv();
  } catch (error) {
    byId('import-status').textContent = error.message;
    byId('import-status').dataset.error = 'true';
  }
});
byId('apply').onclick = () => {
  source.value = preview.text;
  invalidatePreview();
  updateCards();
  report('Cards applied to the draft. Select Save File to write the changes to disk.');
};
window.addEventListener('beforeunload', (event) => {
  if (dirty()) event.preventDefault();
});
run(async () => {
  showLibraryStatus(await refresh());
  if (!canWriteFolder) return;
  savedDirectory = await recallDirectory().catch(() => undefined);
  if (!savedDirectory) return;
  reconnect.textContent = `Reconnect ${savedDirectory.name}`;
  reconnect.hidden = false;
  if (await savedDirectory.queryPermission(libraryPermission) === 'granted') {
    await openLibrary(new Library({ directory: savedDirectory }));
    reconnect.hidden = true;
  } else {
    report(`Reconnect ${savedDirectory.name} to continue.`);
  }
});
