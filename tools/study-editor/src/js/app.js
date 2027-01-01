import { appendChapter, findStudyItems, parseCsv, planImport, readIndex, readQuiz } from './format.js';
import { Library } from './library.js';
import { recallDirectory, rememberDirectory } from './library-preferences.js';

const byId = (id) => document.getElementById(id);
const source = byId('source');
const files = byId('files');
const cards = byId('cards');
const deviceScreen = byId('device-screen');
const deviceViewport = byId('device-viewport');
const deviceMode = byId('device-mode');
const readingPage = byId('device-reading');
const deviceKeys = [...deviceScreen.querySelectorAll('.device-keys button')];
const inputKeys = [...byId('device-input').querySelectorAll('button')];
const holdMs = 300;
const csv = byId('csv');
const fields = { id: 'ID', front: 'Front', back: 'Back', ipa: 'IPA', example: 'Example', image: 'JPEG Image' };
let book;
let bookIndex;
let chapterMenu;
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
let chosenAnswer;
let readingIndex = 0;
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
  bookIndex = index;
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
      item.dataset.mode = label.toLowerCase();
      group.append(item);
    }
    files.append(group);
  }
  return index;
}

async function openBook(name) {
  const indexText = await library.read(`${name}/index.md`);
  if (indexText === null) throw new Error('The book index is missing.');
  showIndex(indexText);
  book = name;
  byId('workspace').hidden = false;
  showFile('index.md', indexText);
  updateBookButtons();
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
  if (file === 'index.md' && !bookIndex.deck) openChapterMenu();
  report(text === null ? 'This file is missing. Select Save File to create it.' : '');
}

function updateCards(reset = false, requestedMode) {
  if (reset) chapterMenu = undefined;
  const items = findStudyItems(source.value);
  const fileMode = files.selectedOptions[0]?.dataset.mode;
  const modes = [];
  if (fileMode === 'reading' && source.value.trim()) modes.push(['Reading', 'reading']);
  if (items.some(({ block }) => block[2] === 'card')) modes.push(['Cards', 'card']);
  if (items.some(({ block }) => block[2] === 'quiz')) modes.push(['Quiz', 'quiz']);
  const previousMode = deviceMode.value;
  const mode = requestedMode ?? (!reset && modes.some(([, value]) => value === previousMode) ? previousMode
    : (fileMode === 'quiz' && modes.some(([, value]) => value === 'quiz') ? 'quiz' : modes[0]?.[1]));
  deviceMode.replaceChildren(...modes.map(([label, value]) => option(label, value)));
  deviceMode.value = mode ?? '';
  const previous = reset || mode !== previousMode ? undefined : cardList[Number(cards.value)];
  cardList = items.filter(({ block }) => block[2] === mode);
  const selected = previous && (cardList.find(({ id, block }) => id === previous.id && block.index === previous.block.index) ??
    cardList.find(({ id }) => id && id === previous.id) ??
    cardList.find(({ block }) => source.selectionStart >= block.index && source.selectionStart <= block.index + block[0].length));
  byId('card-navigation').hidden = !cardList.length;
  byId('item-navigation-label').textContent = mode === 'quiz' ? 'Jump to question' : 'Jump to card';
  byId('device-preview').hidden = !mode && (!bookIndex || bookIndex.deck);
  cards.replaceChildren(...cardList.map(({ id }, index) => option(id ?? '(missing ID)', index)));
  cards.value = String(selected ? cardList.indexOf(selected) : 0);
  if (!selected) {
    showingBack = false;
    chosenAnswer = undefined;
    lastRating = undefined;
    if (reset || mode !== previousMode) setPreviewOpen(true);
  }
  if (reset || mode !== previousMode) readingIndex = 0;
  if (!mode && !chapterMenu) setPreviewOpen(false);
  renderCard();
}

function renderCard() {
  byId('device-chapter-menu').hidden = !chapterMenu;
  deviceMode.hidden = Boolean(chapterMenu) || deviceMode.options.length < 2;
  if (chapterMenu) {
    renderChapterMenu();
    return;
  }
  const reading = deviceMode.value === 'reading';
  readingPage.hidden = !reading;
  byId('device-card').hidden = reading;
  byId('device-previous').hidden = byId('device-next').hidden = false;
  byId('device-back').hidden = byId('device-flip').hidden = reading;
  if (reading) {
    renderReading();
    return;
  }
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
  content.dataset.quiz = deviceMode.value === 'quiz';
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
  const previous = Number(cards.value) > 0;
  const next = Number(cards.value) < cardList.length - 1;
  if (deviceMode.value === 'quiz') {
    const quiz = readQuiz(card);
    byId('device-flip').textContent = showingBack ? 'Hold: Show question' : 'Hold: Show answer';
    if (showingBack) {
      if (chosenAnswer !== undefined && quiz.correct >= 0) paragraph(chosenAnswer === quiz.correct ? 'Correct' : 'Incorrect');
      if (quiz.correct >= 0) paragraph(`${'ABCD'[quiz.correct]}. ${quiz.choices[quiz.correct]}`, 'device-choice');
      if (quiz.explanation) paragraph(quiz.explanation);
    } else {
      paragraph(quiz.question);
      quiz.choices.forEach((choice, index) => {
        if (choice) paragraph(`${'ABCD'[index]}. ${choice}`, 'device-choice');
      });
      setDeviceKeys(quiz.choices.map((choice, index) => choice ? 'ABCD'[index] : ''),
        quiz.choices.map((_, index) => () => {
          chosenAnswer = index;
          showingBack = true;
          renderCard();
        }), previous, next);
      return;
    }
    setDeviceKeys(['Back', 'Question', previous ? 'Prev' : '', next ? 'Next' : ''], navigationActions(), previous, next);
    return;
  }
  byId('device-flip').textContent = 'Hold: Flip';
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
  const labels = canRate ? ratings : ['Back', 'Flip', previous ? 'Prev' : '', next ? 'Next' : ''];
  const actions = canRate ? ratings.map((rating) => () => {
    if (!movePreview(1)) {
      lastRating = rating;
      renderCard();
    }
  }) : navigationActions();
  setDeviceKeys(labels, actions, previous, next);
}

function navigationActions() {
  return [closePreview, flipPreview, () => movePreview(-1), () => movePreview(1)];
}

function setDeviceKeys(labels, actions, previous, next) {
  byId('device-previous').disabled = !previous;
  byId('device-next').disabled = !next;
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

function renderReading() {
  let body = source.value;
  for (const { block } of findStudyItems(source.value).reverse()) {
    body = body.slice(0, block.index) + body.slice(block.index + block[0].length);
  }
  const rows = body.replace(/<!--[\s\S]*?-->/g, '').trim().split('\n').map((line) => {
    const row = document.createElement('p');
    const heading = /^#{1,6}\s+/.test(line);
    if (heading) row.className = 'reading-heading';
    row.textContent = line.replace(/^#{1,6}\s+/, '').replace(/^[-*]\s+/, '• ')
      .replace(/!\[([^\]]*)\]\([^)]+\)/g, '$1').replace(/(\*{1,3}|`)(.+?)\1/g, '$2');
    return row;
  });
  readingPage.replaceChildren(...rows);
  showReadingPage();
}

function showReadingPage(step = 0) {
  const height = readingPage.clientHeight;
  if (!height) return false;
  const maxTop = readingPage.scrollHeight - height;
  const previousIndex = readingIndex;
  readingIndex = Math.max(0, Math.min(readingIndex + step, Math.ceil(maxTop / height)));
  readingPage.scrollTop = readingIndex * height;
  const previous = readingIndex > 0;
  const next = readingIndex * height < maxTop;
  setDeviceKeys(['Back', '', previous ? 'Prev' : '', next ? 'Next' : ''], navigationActions(), previous, next);
  return readingIndex !== previousIndex;
}

function setPreviewOpen(open) {
  deviceViewport.hidden = !open;
  byId('device-input').hidden = !open;
  byId('open-card-preview').hidden = open || !deviceMode.value;
}

function closePreview() {
  if (chapterMenu) {
    if (chapterMenu.chapter) {
      openChapterMenu(undefined, bookIndex.chapters.indexOf(chapterMenu.chapter));
    } else {
      chapterMenu = undefined;
      setPreviewOpen(Boolean(deviceMode.value));
      renderCard();
      if (deviceViewport.hidden) files.focus();
    }
    return;
  }
  const chapter = !bookIndex?.deck && bookIndex?.chapters.find(({ src, flashcards, quiz }) =>
    [src, flashcards, quiz].includes(activeFile));
  if (chapter) {
    if (chapter.flashcards || chapter.quiz) openChapterMenu(chapter);
    else openChapterMenu(undefined, bookIndex.chapters.indexOf(chapter));
    deviceViewport.focus();
    return;
  }
  setPreviewOpen(false);
  byId('open-card-preview').focus();
}

function flipPreview() {
  if (chapterMenu) return;
  if (deviceMode.value === 'reading') return;
  chosenAnswer = undefined;
  showingBack = !showingBack;
  renderCard();
}

function movePreview(step) {
  if (chapterMenu) {
    const { rows, index } = chapterMenu;
    if (rows.length < 2) return false;
    chapterMenu.index = (index + step + rows.length) % rows.length;
    renderChapterMenu();
    return true;
  }
  if (deviceMode.value === 'reading') return showReadingPage(step);
  const next = Number(cards.value) + step;
  if (!cardList[next]) return false;
  cards.value = String(next);
  selectPreviewCard();
  return true;
}

function openChapterMenu(chapter, index = 0) {
  const rows = chapter
    ? [['Read Chapter', chapter.src], ['Flashcards', chapter.flashcards], ['Quiz', chapter.quiz]]
      .filter(([, file]) => file).map(([label, file]) => ({ label, file }))
    : bookIndex.chapters.map((entry) => ({ label: entry.title, chapter: entry }));
  chapterMenu = { chapter, index, rows };
  setPreviewOpen(true);
  renderCard();
}

function chooseChapterRow() {
  const { file, chapter } = chapterMenu.rows[chapterMenu.index];
  if (chapter?.flashcards || chapter?.quiz) {
    openChapterMenu(chapter);
    deviceViewport.focus();
    return;
  }
  return run(async () => {
    if (!canLeave()) return;
    const path = file ?? chapter.src;
    const text = await library.read(`${book}/${path}`);
    showFile(path, text);
  }).then(() => {
    if (!deviceViewport.hidden) deviceViewport.focus();
  });
}

function renderChapterMenu() {
  const { chapter, index, rows } = chapterMenu;
  byId('device-card').hidden = true;
  readingPage.hidden = true;
  byId('device-back').hidden = byId('device-flip').hidden = true;
  byId('device-chapter-title').textContent = chapter?.title ?? bookIndex.title;
  const container = byId('device-chapter-rows');
  container.replaceChildren(...rows.map(({ label }, row) => {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = label;
    button.setAttribute('aria-current', String(row === index));
    button.onclick = () => {
      chapterMenu.index = row;
      renderChapterMenu();
      chooseChapterRow();
    };
    return button;
  }));
  const selected = container.children[index];
  if (selected.offsetTop < container.scrollTop || selected.offsetTop + selected.offsetHeight > container.scrollTop + container.clientHeight) {
    container.scrollTop = selected.offsetTop;
  }
  const previous = index > 0;
  const next = index + 1 < rows.length;
  setDeviceKeys(['Back', 'Select', 'Up', 'Down'], [closePreview, chooseChapterRow, () => movePreview(-1), () => movePreview(1)], previous, next);
  byId('device-previous').hidden = byId('device-next').hidden = true;
}

function selectPreviewCard() {
  showingBack = false;
  chosenAnswer = undefined;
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
deviceMode.onchange = () => updateCards(true, deviceMode.value);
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
const pressedKeys = new Map();
deviceViewport.onkeydown = (event) => {
  if (event.target !== deviceViewport || event.altKey || event.ctrlKey || event.metaKey) return;
  const shortcut = event.key === 'Backspace' ? 'Escape' : event.key;
  const key = inputKeys.find((button) => button.dataset.key === shortcut);
  if (!key) return;
  event.preventDefault();
  if (event.repeat || key.disabled) return;
  pressedKeys.set(event.key, key);
  key.toggleAttribute('data-pressed', true);
  const edge = edgeKeys.get(event.key);
  if (edge) edge.start(event.key);
  else key.click();
};
deviceViewport.onkeyup = (event) => {
  const button = pressedKeys.get(event.key);
  pressedKeys.delete(event.key);
  if (button && ![...pressedKeys.values()].includes(button)) button.removeAttribute('data-pressed');
  edgeKeys.get(event.key)?.finish(event.key, true);
};
deviceViewport.onblur = () => {
  for (const button of pressedKeys.values()) button.removeAttribute('data-pressed');
  pressedKeys.clear();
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
