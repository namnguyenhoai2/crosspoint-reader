import { appendChapter, chapterContentPath, editIndexChapter, editIndexTitle, findCards, findStudyItems, readIndex, readQuiz, removeIndexChapter, suggestChapterId } from './format.js';
import { cardFields, replaceCard } from './card-editor.js';
import { Library } from './library.js';
import { readEditorPreference, recallDirectory, rememberDirectory, writeEditorPreference } from './library-preferences.js';

const byId = (id) => document.getElementById(id);
const source = byId('source');
const files = byId('files');
const cards = byId('cards');
const deviceScreen = byId('device-screen');
const deviceViewport = byId('device-viewport');
const deviceFocus = byId('device-focus');
const deviceMode = byId('device-mode');
const zoomLevel = byId('zoom-level');
const zoomCustom = byId('zoom-custom');
const zoomFit = byId('zoom-fit');
const readingPage = byId('device-reading');
const deviceKeys = [...deviceScreen.querySelectorAll('.device-keys button')];
const inputKeys = [...byId('device-input').querySelectorAll('button')];
const cardForm = byId('card-form');
const indexForm = byId('index-form');
const indexChapter = byId('index-chapter');
const indexEditor = byId('index-editor');
const bookTitleInput = byId('index-book-title');
const newChapterForm = byId('chapter');
const addChapterDialog = byId('add-chapter-dialog');
const editChapterDialog = byId('edit-chapter-dialog');
const holdMs = 300;
let book;
let bookIndex;
let indexDraft;
let indexError;
let editingIndexChapter;
let editChapterInitial;
let customChapterId = false;
let chapterMenu;
let library;
let savedLibrary;
let libraryId;
const libraryPermission = { mode: 'readwrite' };
let activeFile;
let original;
let busy = false;
let notificationTimer;
let cardList = [];
let cardEdit;
let showingBack = false;
let chosenAnswer;
let readingIndex = 0;
let lastRating;
let zoom = 50;
let fitPreview = true;
let historyLibraryId;
let activeHistoryEntry = history.state?.crossStudy ?? { position: 0, route: null };
let pendingHistoryEntry;
let restoringHistory = false;
if (!history.state?.crossStudy) history.replaceState({ crossStudy: activeHistoryEntry }, '');
const ratings = ['Again', 'Hard', 'Good', 'Easy'];

function report(message, error = false) {
  byId('status').textContent = message;
  byId('status').dataset.error = error;
}

function notifySave(message) {
  const notification = byId('save-notification');
  window.clearTimeout(notificationTimer);
  notification.textContent = message;
  notificationTimer = window.setTimeout(() => {
    notification.textContent = '';
  }, 3500);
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
    processBrowserHistory();
  }
}

function currentText() {
  if (source.value === (original ?? '').replace(/\r\n?/g, '\n')) return original ?? '';
  return original?.includes('\r\n') ? source.value.replace(/\n/g, '\r\n') : source.value;
}

function dirty() {
  return Boolean(indexError) || currentText() !== (original ?? '');
}

function hasCardDraft() {
  return Boolean(cardEdit && Object.keys(cardEdit.fields).some((key) => cardEdit.fields[key] !== cardEdit.original[key]));
}

async function resolveEditorDraft(includeFile = false) {
  const card = hasCardDraft();
  if (!card && !(includeFile && dirty())) return true;
  const dialog = byId('editor-draft-dialog');
  dialog.returnValue = 'stay';
  const target = card ? 'Card' : indexDraft ? 'Index' : 'File';
  byId('editor-draft-title').textContent = `Save changes to this ${target.toLowerCase()}?`;
  const save = byId('save-and-continue');
  save.textContent = library.directory ? `Save ${target}` : `Download ${card ? 'Card File' : target}`;
  save.disabled = Boolean(indexError);
  const result = new Promise((resolve) => dialog.addEventListener('close', () => resolve(dialog.returnValue), { once: true }));
  dialog.showModal();
  const choice = await result;
  if (choice === 'stay') return false;
  if (choice === 'save') await saveActiveFile();
  else if (card) {
    cardEdit = undefined;
    renderCard();
  } else showFile(activeFile, original, false);
  return true;
}

async function canLeave() {
  if (hasChapterDialogDraft() && !window.confirm('Discard changes in the chapter dialog?')) return false;
  if (!await resolveEditorDraft(true)) return false;
  if (addChapterDialog.open) addChapterDialog.close();
  if (editChapterDialog.open) editChapterDialog.close();
  return true;
}

function hasChapterDialogDraft() {
  if (addChapterDialog.open) {
    const data = new FormData(newChapterForm);
    return !data.has('reading') || [...data].some(([field, value]) => field !== 'reading' && Boolean(value));
  }
  return editChapterDialog.open && chapterFormSnapshot() !== editChapterInitial;
}

function chapterFormSnapshot() {
  return JSON.stringify([...new FormData(indexForm)]);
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
      if (await canLeave()) await openBook(name);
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
function showIndex(index) {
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
      item.dataset.mode = label.toLowerCase();
      group.append(item);
    }
    files.append(group);
  }
  return index;
}

async function openBook(name, preferredFile, preferredChapter) {
  const indexText = await library.read(`${name}/index.md`);
  if (indexText === null) throw new Error('The book index is missing.');
  const index = readIndex(indexText);
  const listed = index.chapters.some(({ src, flashcards, quiz }) => [src, flashcards, quiz].includes(preferredFile));
  const file = preferredFile && listed ? preferredFile : 'index.md';
  const text = file === 'index.md' ? indexText : await library.read(`${name}/${file}`);
  showIndex(index);
  book = name;
  byId('workspace').hidden = false;
  showFile(file, text, true, preferredChapter);
  updateBookButtons();
}

function showFile(file, text, resetCard = true, preferredChapter) {
  cardEdit = undefined;
  indexError = undefined;
  if (resetCard) {
    indexEditor.open = false;
    editingIndexChapter = undefined;
    if (addChapterDialog.open) addChapterDialog.close();
    if (editChapterDialog.open) editChapterDialog.close();
  }
  indexDraft = file === 'index.md' ? readIndex(text) : undefined;
  byId('editor-heading').after(byId('status'));
  activeFile = file;
  original = text;
  source.value = text ?? '';
  files.value = file;
  byId('filename').textContent = file;
  updateCards(resetCard);
  if (indexDraft) {
    const selected = syncIndexForm(preferredChapter ?? (!resetCard ? indexChapter.value : undefined));
    if (!indexDraft.deck) {
      if (!resetCard && chapterMenu?.chapter) refreshIndexPreview();
      else openChapterMenu(undefined, selected);
    }
    else syncChapterContext();
  }
  report(text === null ? 'This file is missing. Select Save File to create it.' : '');
  if (libraryId) writeEditorPreference(`open-file:${libraryId}`, { book, file });
  if (resetCard) rememberScreen(file);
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
  cardList = mode === 'card' || mode === 'quiz' ? items.filter(({ block }) => block[2] === mode) : [];
  const selected = previous && (cardList.find(({ id, block }) => id === previous.id && block.index === previous.block.index) ??
    cardList.find(({ id }) => id && id === previous.id) ??
    cardList.find(({ block }) => source.selectionStart >= block.index && source.selectionStart <= block.index + block[0].length));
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
  syncItemNavigation();
  syncCardEditor();
  byId('device-chapter-menu').hidden = !chapterMenu;
  deviceMode.hidden = Boolean(chapterMenu) || deviceMode.options.length < 2;
  if (chapterMenu) {
    renderChapterMenu();
    return;
  }
  syncChapterContext();
  const reading = deviceMode.value === 'reading';
  readingPage.hidden = !reading;
  byId('device-card').hidden = reading;
  byId('device-previous').hidden = byId('device-next').hidden = false;
  byId('device-back').hidden = byId('device-flip').hidden = reading;
  if (reading) {
    renderReading();
    return;
  }
  let card = cardList[Number(cards.value)];
  if (!card) return;
  if (cardEdit?.item === card && hasCardDraft()) {
    try {
      card = findCards(replaceCard(card.block[0], 0, cardEdit.fields))[0] ?? card;
    } catch {
      // Keep the saved preview while a field is temporarily invalid.
    }
  }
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
    byId('question-position').textContent = `Question ${Number(cards.value) + 1} / ${cardList.length}`;
    byId('question-text').textContent = quiz.question;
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
  deviceFocus.disabled = !open;
  byId('device-input').hidden = !open;
  const indexPreview = indexDraft && !indexDraft.deck;
  const reopen = byId('open-card-preview');
  reopen.textContent = indexPreview ? 'Open Index' : 'Open card';
  reopen.hidden = open || (!deviceMode.value && !indexPreview);
  syncItemNavigation();
  updateKeyboardStatus();
}

function syncItemNavigation() {
  const mode = deviceMode.value;
  const visible = !chapterMenu && !deviceViewport.hidden && cardList.length > 0 && (mode === 'card' || mode === 'quiz');
  byId('card-navigation').hidden = !visible;
  byId('question-context').hidden = !visible || mode !== 'quiz';
}

function updateKeyboardStatus() {
  const active = !deviceViewport.hidden && document.activeElement === deviceViewport && document.hasFocus();
  byId('device-preview').toggleAttribute('data-keyboard-active', active);
  const status = byId('device-keyboard-status');
  const label = active ? 'Keyboard active' : 'Keyboard inactive';
  if (status.textContent !== label) status.textContent = label;
}

function focusDeviceViewport() {
  if (!deviceViewport.hidden) deviceViewport.focus({ preventScroll: true });
}

function closePreview() {
  if (dirty() || hasCardDraft()) {
    return run(async () => {
      if (await resolveEditorDraft(true)) closePreview();
    }).then(() => {
      if (deviceViewport.hidden) byId('open-card-preview').focus({ preventScroll: true });
      else focusDeviceViewport();
    });
  }
  if (chapterMenu) {
    if (chapterMenu.chapter) {
      const chapters = (indexDraft ?? bookIndex).chapters;
      openChapterMenu(undefined, Math.max(0, chapters.findIndex(({ id }) => id === chapterMenu.chapter.id)));
    } else {
      chapterMenu = undefined;
      setPreviewOpen(Boolean(deviceMode.value));
      renderCard();
      if (deviceMode.value) rememberScreen(activeFile);
      if (deviceViewport.hidden) byId('open-card-preview').focus();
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
    if (indexDraft && indexError) return false;
    const { rows, index } = chapterMenu;
    if (rows.length < 2) return false;
    chapterMenu.index = (index + step + rows.length) % rows.length;
    renderChapterMenu();
    return true;
  }
  if (deviceMode.value === 'reading') return showReadingPage(step);
  const next = Number(cards.value) + step;
  if (!cardList[next]) return false;
  if (hasCardDraft()) {
    run(async () => {
      if (await resolveEditorDraft()) movePreview(step);
    });
    return true;
  }
  cards.value = String(next);
  selectPreviewCard();
  return true;
}

function openChapterMenu(chapter, index = 0) {
  const chapters = (indexDraft ?? bookIndex).chapters;
  const rows = chapter
    ? chapterContentOptions(chapter).filter(({ path }) => path).map(({ label, path: file, icon }) => ({ label, file, icon }))
    : chapters.map((entry) => ({ label: entry.title, chapter: entry }));
  chapterMenu = { chapter, index, rows };
  setPreviewOpen(true);
  renderCard();
  rememberScreen('index.md', chapter?.id);
}

function rememberScreen(file, chapter) {
  if (restoringHistory || !historyLibraryId || history.state?.crossStudy?.position !== activeHistoryEntry.position) return;
  const route = { library: historyLibraryId, book, file, chapter };
  const previous = activeHistoryEntry.route;
  if (previous?.library === route.library && previous.book === route.book && previous.file === route.file &&
      previous.chapter === route.chapter) return;
  activeHistoryEntry = { position: activeHistoryEntry.position + 1, route };
  history.pushState({ crossStudy: activeHistoryEntry }, '');
}

async function restoreScreen(route) {
  if (!library) return;
  if (!route?.book || route.library !== historyLibraryId) {
    clearWorkspace();
    showLibraryStatus(await refresh());
    return;
  }
  await openBook(route.book, route.file, route.chapter);
  if (route.chapter && !bookIndex.deck) {
    const chapter = bookIndex.chapters.find(({ id }) => id === route.chapter);
    if (chapter?.flashcards || chapter?.quiz) openChapterMenu(chapter);
  }
}

function returnToActiveHistoryEntry() {
  pendingHistoryEntry = undefined;
  const position = history.state?.crossStudy?.position;
  if (position !== undefined && position !== activeHistoryEntry.position) {
    history.go(activeHistoryEntry.position - position);
  }
}

function processBrowserHistory() {
  if (busy || !pendingHistoryEntry) return;
  const entry = pendingHistoryEntry;
  pendingHistoryEntry = undefined;
  if (entry.position === activeHistoryEntry.position) return;
  run(async () => {
    try {
      if (!await canLeave()) {
        returnToActiveHistoryEntry();
        return;
      }
      restoringHistory = true;
      await restoreScreen(entry.route);
      activeHistoryEntry = entry;
    } catch (error) {
      returnToActiveHistoryEntry();
      throw error;
    } finally {
      restoringHistory = false;
    }
  });
}

function chooseChapterRow() {
  const { file, chapter } = chapterMenu.rows[chapterMenu.index];
  if (chapter?.flashcards || chapter?.quiz) {
    openChapterMenu(chapter);
    deviceViewport.focus();
    return;
  }
  return openChapterFile(file ?? chapter.src);
}

function openChapterFile(path, preferredChapter) {
  if (indexDraft && dirty()) {
    report('Save Index before opening a chapter.', true);
    return;
  }
  return run(async () => {
    if (!await canLeave()) return;
    const text = await library.read(`${book}/${path}`);
    showFile(path, text, true, preferredChapter);
  }).then(() => {
    if (!deviceViewport.hidden) deviceViewport.focus();
  });
}

function renderChapterMenu({ preserveLeftMenu = false } = {}) {
  const { chapter, index, rows } = chapterMenu;
  byId('device-card').hidden = true;
  readingPage.hidden = true;
  byId('device-back').hidden = byId('device-flip').hidden = true;
  byId('device-chapter-title').textContent = chapter?.title ?? (indexDraft ?? bookIndex).title;
  if (indexDraft && !chapter && !indexError && indexChapter.value !== rows[index].chapter.id) {
    selectIndexChapter(rows[index].chapter.id);
  }
  const container = byId('device-chapter-rows');
  container.replaceChildren(...rows.map(({ label, icon }, row) => {
    const button = document.createElement('button');
    button.type = 'button';
    if (icon) button.append(chapterRowIcon(icon));
    const text = document.createElement('span');
    text.textContent = label;
    button.append(text);
    button.setAttribute('aria-current', String(row === index));
    button.onclick = () => {
      if (indexDraft && !chapter && indexError) return;
      const alreadySelected = chapterMenu.index === row;
      chapterMenu.index = row;
      renderChapterMenu();
      if (!indexDraft || chapter || alreadySelected) chooseChapterRow();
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
  syncChapterContext({ preserveLeftMenu });
}

function syncChapterContext({ preserveLeftMenu = false } = {}) {
  syncEditorBreadcrumbs();
  const row = chapterMenu?.rows[chapterMenu.index];
  const chapter = chapterMenu?.chapter ?? row?.chapter ?? indexDraft?.chapters.find(({ id }) => id === indexChapter.value);
  const context = byId('chapter-context');
  context.hidden = !chapter;
  const canEdit = Boolean(indexDraft && !chapterMenu?.chapter);
  if (!chapter) return;
  const list = byId('chapter-list');
  byId('chapter-list-panel').hidden = !row?.chapter;
  byId('add-chapter').hidden = !canEdit || indexDraft.deck;
  if (row?.chapter && preserveLeftMenu) {
    for (const [index, item] of [...list.children].entries()) {
      item.firstElementChild.setAttribute('aria-current', String(index === chapterMenu.index));
    }
  } else if (row?.chapter) {
    list.replaceChildren(...chapterMenu.rows.map(({ label, chapter: entry }, index) => {
      const button = document.createElement('button');
      button.type = 'button';
      button.textContent = label;
      button.setAttribute('aria-current', String(index === chapterMenu.index));
      button.onclick = () => {
        if (indexDraft && indexError) return;
        chapterMenu.index = index;
        renderChapterMenu({ preserveLeftMenu: true });
      };
      button.ondblclick = () => {
        if (indexDraft && indexError) return;
        chooseChapterRow();
      };
      const row = document.createElement('div');
      row.className = 'chapter-list-row';
      row.append(button);
      if (canEdit) row.append(chapterEditButton(entry, index));
      return row;
    }));
  }
  const title = byId('selected-chapter-title');
  title.textContent = chapter.title;
  const insideChapter = Boolean(chapterMenu?.chapter);
  const showHeading = insideChapter || !indexDraft || indexDraft.deck;
  byId('selected-chapter-heading').hidden = !showHeading;
  const edit = byId('selected-chapter-edit');
  edit.replaceChildren(...(insideChapter || indexDraft?.deck ? [chapterEditButton(chapter)] : []));
  const actions = byId('selected-chapter-actions');
  if (indexDraft && !insideChapter) {
    actions.replaceChildren();
    return;
  }
  if (insideChapter && preserveLeftMenu) {
    for (const [index, button] of [...actions.children].entries()) {
      button.setAttribute('aria-current', String(index === chapterMenu.index));
    }
    return;
  }
  actions.replaceChildren(...chapterContentOptions(chapter).filter(({ path }) => path).map(({ label, path, icon }, index) => {
    const button = document.createElement('button');
    button.type = 'button';
    if (icon) button.append(chapterRowIcon(icon));
    button.append(label);
    if (row?.file === path) button.setAttribute('aria-current', 'true');
    button.onclick = () => {
      chapterMenu.index = index;
      renderChapterMenu({ preserveLeftMenu: true });
    };
    button.ondblclick = chooseChapterRow;
    return button;
  }));
}

function chapterRowIcon(icon) {
  const namespace = 'http://www.w3.org/2000/svg';
  const graphic = document.createElementNS(namespace, 'svg');
  const symbol = document.createElementNS(namespace, 'use');
  graphic.setAttribute('class', 'button-icon');
  graphic.setAttribute('aria-hidden', 'true');
  symbol.setAttribute('href', `/images/lucide/icons.svg#${icon}`);
  graphic.append(symbol);
  return graphic;
}

function chapterContentOptions(chapter) {
  if ((indexDraft ?? bookIndex).deck) return [{ label: 'Flashcards', field: 'src', path: chapter.src }];
  return [
    { label: 'Read Chapter', field: 'src', path: chapter.src, icon: 'book-open' },
    { label: 'Flashcards', field: 'flashcards', path: chapter.flashcards, icon: 'playing-cards-fan' },
    { label: 'Quiz', field: 'quiz', path: chapter.quiz, icon: 'file-text' },
  ];
}

function syncEditChapterActions() {
  const id = indexChapter.value;
  const chapter = indexDraft.chapters.find((entry) => entry.id === id);
  const container = byId('edit-chapter-actions');
  byId('edit-chapter-title').textContent = `Edit Chapter · ${chapter.title}`;
  const remove = byId('remove-chapter');
  remove.disabled = indexDraft.chapters.length === 1;
  remove.title = remove.disabled ? 'The book must keep at least one chapter' : 'Remove from the index draft';
  const items = chapterContentOptions(chapter).map((item) => ({ ...item, input: indexForm.elements.namedItem(item.field) }));
  const linkedItems = items.filter(({ input }) => input.value.trim()).length;
  container.replaceChildren(...items.map(({ label, field, input }) => {
    const button = document.createElement('button');
    button.type = 'button';
    button.dataset.chapterContent = field;
    const missing = !input.value.trim();
    button.textContent = missing ? `+ Add ${field === 'src' && !indexDraft.deck ? 'Reading' : label}` : label;
    button.onclick = () => {
      if (missing) {
        input.value = chapterContentPath(id, field === 'src' ? (indexDraft.deck ? 'flashcards' : 'read') : field);
        byId('chapter-paths').open = true;
        syncEditChapterActions();
        input.focus();
      } else if (hasChapterDialogDraft() || dirty()) {
        byId('edit-chapter-error').textContent = 'Apply changes and use Save Index before opening the file.';
      } else {
        editChapterDialog.close();
        openChapterFile(input.value.trim());
      }
    };
    if (missing) return button;
    const group = document.createElement('div');
    group.className = 'chapter-content-action';
    const unlink = document.createElement('button');
    unlink.type = 'button';
    unlink.className = 'remove-chapter-content';
    unlink.textContent = '×';
    unlink.title = `Remove ${label} from this chapter`;
    unlink.setAttribute('aria-label', unlink.title);
    unlink.onclick = () => {
      if (linkedItems === 1) {
        if (indexDraft.chapters.length === 1) {
          byId('edit-chapter-error').textContent = 'The book must keep at least one chapter with content.';
        } else if (window.confirm(`This is the last content item. Remove “${chapter.title}” from the index draft?`)) {
          removeChapterFromDraft();
        }
        return;
      }
      input.value = '';
      byId('edit-chapter-error').textContent = '';
      syncEditChapterActions();
      container.querySelector(`[data-chapter-content="${field}"]`).focus();
    };
    group.append(button, unlink);
    return group;
  }));
}

function chapterEditButton(chapter, index) {
  const button = document.createElement('button');
  button.type = 'button';
  button.textContent = index === undefined ? 'Edit Chapter' : 'Edit';
  button.dataset.chapterEdit = chapter.id;
  button.setAttribute('aria-label', `Edit ${chapter.title}`);
  button.setAttribute('aria-controls', 'edit-chapter-dialog');
  button.setAttribute('aria-haspopup', 'dialog');
  const openEditor = () => {
    if (indexError) return;
    editingIndexChapter = chapter.id;
    selectIndexChapter(chapter.id);
    if (chapterMenu && index !== undefined) {
      chapterMenu.index = index;
      renderChapterMenu();
    } else syncChapterContext();
    editChapterInitial = chapterFormSnapshot();
    byId('edit-chapter-error').textContent = '';
    byId('chapter-paths').open = false;
    syncEditChapterActions();
    editChapterDialog.showModal();
  };
  button.onclick = () => {
    if (indexDraft) {
      openEditor();
      return;
    }
    run(async () => {
      if (!await canLeave()) return;
      const text = await library.read(`${book}/index.md`);
      if (text === null) throw new Error('The book index is missing.');
      const index = readIndex(text);
      if (!index.chapters.some(({ id }) => id === chapter.id)) throw new Error('This chapter is no longer in the index.');
      showIndex(index);
      showFile('index.md', text, false, chapter.id);
      openEditor();
    });
  };
  return button;
}

function syncEditorBreadcrumbs() {
  const breadcrumbs = byId('editor-breadcrumbs');
  const chapter = chapterMenu?.chapter ?? (!chapterMenu && bookIndex.chapters.find(({ src, flashcards, quiz }) =>
    [src, flashcards, quiz].includes(activeFile)));
  const chapters = (indexDraft ?? bookIndex).chapters;
  const chapterIndex = Math.max(0, chapters.findIndex(({ id }) => id === chapter?.id));
  const chapterHasMenu = chapter && !bookIndex.deck && Boolean(chapter.flashcards || chapter.quiz);
  const sections = [['Book Index', !chapter && activeFile === 'index.md' ? undefined : () => {
    if (!indexDraft) return openChapterFile('index.md', chapter?.id);
    if (indexDraft.deck) return;
    openChapterMenu(undefined, chapterIndex);
    focusDeviceViewport();
  }]];

  if (chapter) {
    sections.push([chapter.title, !chapterMenu && chapterHasMenu ? () => run(async () => {
      if (!await canLeave()) return;
      openChapterMenu(chapter);
    }).then(focusDeviceViewport) : undefined]);
    if (!chapterMenu && chapterHasMenu) {
      const modeLabel = { reading: 'Read Chapter', card: 'Flashcards', quiz: 'Quiz' }[deviceMode.value];
      const fileLabel = activeFile === chapter.flashcards ? 'Flashcards' : activeFile === chapter.quiz ? 'Quiz' : 'Read Chapter';
      sections.push([modeLabel ?? fileLabel]);
    }
  }

  breadcrumbs.replaceChildren();
  for (const [index, [label, action]] of sections.entries()) {
    if (index) {
      const separator = document.createElement('span');
      separator.textContent = '›';
      separator.setAttribute('aria-hidden', 'true');
      breadcrumbs.append(separator);
    }
    const item = document.createElement(action ? 'button' : 'span');
    item.textContent = label;
    if (action) {
      item.type = 'button';
      item.onclick = action;
    }
    if (index === sections.length - 1) item.setAttribute('aria-current', 'page');
    breadcrumbs.append(item);
  }
}

function selectPreviewCard() {
  showingBack = false;
  chosenAnswer = undefined;
  lastRating = undefined;
  setPreviewOpen(true);
  renderCard();
}

function syncCardEditor() {
  const item = !chapterMenu && deviceMode.value === 'card' &&
    files.selectedOptions[0]?.dataset.mode === 'cards' && !dirty() ? cardList[Number(cards.value)] : undefined;
  if (item && cardEdit?.item !== item) {
    const fields = cardFields(item);
    cardEdit = fields ? { item, original: fields, fields: { ...fields } } : undefined;
    if (cardEdit) {
      for (const [key, value] of Object.entries(fields)) cardForm.elements.namedItem(key).value = value;
    }
  }
  const editing = Boolean(item && cardEdit?.item === item);
  cardForm.hidden = !editing;
  const showIndexFields = Boolean(indexDraft && !chapterMenu?.chapter);
  indexEditor.hidden = !showIndexFields;
  byId('index-book-title-field').hidden = !showIndexFields;
  if (indexDraft && source.parentElement !== indexEditor) indexEditor.append(source);
  else if (!indexDraft && source.parentElement === indexEditor) byId('source-position').after(source);
  byId('file-actions').hidden = Boolean(indexDraft || (chapterMenu && !dirty()));
  source.hidden = editing || Boolean(!indexDraft && chapterMenu && !dirty());
  updateSaveButton();
  if (!editing) return;
  byId('editing-card').textContent = `Card ${Number(cards.value) + 1} / ${cardList.length} · ${item.id ?? '(missing ID)'}`;
  byId('edit-front-fields').hidden = showingBack;
  byId('edit-back-fields').hidden = !showingBack;
  byId('edit-front').setAttribute('aria-pressed', String(!showingBack));
  byId('edit-back').setAttribute('aria-pressed', String(showingBack));
}

function updateSaveButton() {
  const save = byId('save');
  const card = !cardForm.hidden || hasCardDraft();
  const action = library.directory ? 'Save' : 'Download';
  const target = card ? (library.directory ? 'Card' : 'Card File') : indexDraft ? 'Index' : 'File';
  save.textContent = `${action} ${target}`;
  save.disabled = Boolean(indexError) || Boolean(library.directory && !(hasCardDraft() || dirty() || original === null));
}

function selectIndexChapter(id) {
  const index = Math.max(0, indexDraft.chapters.findIndex((chapter) => chapter.id === id));
  const chapter = indexDraft.chapters[index];
  indexChapter.value = chapter.id;
  indexChapter.dataset.selected = chapter.id;
  byId('index-chapter-position').textContent = `Chapter ${index + 1} / ${indexDraft.chapters.length}`;
  for (const [name, value] of Object.entries({ chapterTitle: chapter.title, src: chapter.src, flashcards: chapter.flashcards, quiz: chapter.quiz })) {
    indexForm.elements.namedItem(name).value = value ?? '';
  }
  return index;
}

function syncIndexForm(selectedId) {
  byId('index-chapter-picker').hidden = !indexDraft.deck || indexDraft.chapters.length < 2;
  byId('index-source-label').textContent = indexDraft.deck ? 'Cards' : 'Reading';
  indexForm.elements.namedItem('src').required = indexDraft.deck;
  byId('index-flashcards-field').hidden = byId('index-quiz-field').hidden = indexDraft.deck;
  bookTitleInput.value = indexDraft.title;
  indexChapter.replaceChildren(...indexDraft.chapters.map(({ title, id }) => option(title, id)));
  return selectIndexChapter(selectedId);
}

function refreshIndexPreview() {
  if (chapterMenu?.chapter) {
    const chapter = indexDraft.chapters.find(({ id }) => id === chapterMenu.chapter.id);
    if (!chapter) {
      openChapterMenu();
      return;
    }
    const file = chapterMenu.rows[chapterMenu.index].file;
    const index = chapterContentOptions(chapter).filter(({ path }) => path).findIndex(({ path }) => path === file);
    openChapterMenu(chapter, Math.max(0, index));
  } else if (chapterMenu) {
    chapterMenu.rows = indexDraft.chapters.map((chapter) => ({ label: chapter.title, chapter }));
    chapterMenu.index = Math.max(0, indexDraft.chapters.findIndex(({ id }) => id === indexChapter.value));
    renderChapterMenu();
  } else syncChapterContext();
}

async function saveCard() {
  if (!hasCardDraft()) return;
  const text = replaceCard(original, cardList.indexOf(cardEdit.item), cardEdit.fields);
  await library.save(book, activeFile, text, original);
  showFile(activeFile, text, false);
  if (library.directory) report('Card saved.');
  else downloadFile(text);
}

function downloadFile(text) {
  const url = URL.createObjectURL(new Blob([text], { type: 'text/markdown;charset=utf-8' }));
  const link = document.createElement('a');
  link.href = url;
  link.download = activeFile.split('/').at(-1);
  link.click();
  window.setTimeout(() => URL.revokeObjectURL(url), 1000);
  report(`Download started. Put the file at ${book}/${activeFile} in your library.`);
}

function setZoom(value) {
  zoom = value;
  deviceScreen.style.zoom = `${zoom}%`;
  deviceViewport.style.setProperty('--device-viewport-height', `${Math.ceil(792 * zoom / 100) + 34}px`);
  zoomFit.setAttribute('aria-pressed', String(fitPreview));
  zoomCustom.hidden = zoom % 25 === 0;
  zoomCustom.value = zoomCustom.hidden ? '' : String(zoom);
  zoomCustom.textContent = zoomCustom.hidden ? '' : `${zoom}%`;
  zoomLevel.value = String(zoom);
  byId('zoom-out').disabled = zoom <= 25;
  byId('zoom-in').disabled = zoom >= 200;
}

function fitDevice() {
  if (!fitPreview || !deviceViewport.clientWidth) return;
  // Reserve the viewport padding and fit the framebuffer on both axes.
  const width = (deviceViewport.clientWidth - 32) / 528;
  const height = (parseFloat(getComputedStyle(deviceViewport).maxHeight) - 34) / 792;
  setZoom(Math.max(1, Math.floor(Math.min(width, height, 2) * 100)));
}

function stepZoom(direction) {
  fitPreview = false;
  setZoom(Math.min(200, Math.max(25, zoom + direction * 5)));
}

const hideLibrary = byId('hide-library');
const showLibrary = byId('show-library');
function setLibraryHidden(hidden) {
  byId('library-panel').hidden = hidden;
  showLibrary.hidden = !hidden;
}

setLibraryHidden(readEditorPreference('library-hidden') === true);
hideLibrary.onclick = () => {
  setLibraryHidden(true);
  writeEditorPreference('library-hidden', true);
  showLibrary.focus();
};
showLibrary.onclick = () => {
  setLibraryHidden(false);
  writeEditorPreference('library-hidden', false);
  hideLibrary.focus();
};
async function openLibrary(next, id) {
  const data = { root: next.name, books: await next.books() };
  library = next;
  libraryId = id;
  historyLibraryId = id ?? crypto.randomUUID();
  clearWorkspace();
  byId('refresh').disabled = !library.directory;
  showLibraryStatus(await refresh(data));
  if (!library.directory) report('Files are edited in this tab. Download each file and copy it into the matching book folder.');
  const route = activeHistoryEntry.route;
  if (route?.library === historyLibraryId) {
    if (data.books.includes(route.book)) {
      restoringHistory = true;
      try {
        await restoreScreen(route);
      } finally {
        restoringHistory = false;
      }
    }
    return;
  }
  if (history.state?.crossStudy?.position !== activeHistoryEntry.position) return;
  activeHistoryEntry = { position: activeHistoryEntry.position, route: { library: historyLibraryId } };
  history.replaceState({ crossStudy: activeHistoryEntry }, '');
  if (id) {
    const location = readEditorPreference(`open-file:${id}`);
    if (data.books.includes(location?.book)) await openBook(location.book, location.file);
  }
}

function clearWorkspace() {
  book = undefined;
  bookIndex = undefined;
  chapterMenu = undefined;
  activeFile = undefined;
  original = null;
  cardEdit = undefined;
  indexDraft = undefined;
  indexError = undefined;
  source.value = '';
  byId('workspace').hidden = true;
  byId('workspace').before(byId('status'));
}

const folderInput = byId('library-files');
const reconnect = byId('reconnect-library');
const canWriteFolder = typeof window.showDirectoryPicker === 'function';
reconnect.onclick = () => run(async () => {
  if (!savedLibrary || !await canLeave()) return;
  if (await savedLibrary.directory.requestPermission(libraryPermission) !== 'granted') {
    report('Access was not granted. Reconnect or choose a different folder.', true);
    return;
  }
  await openLibrary(new Library(savedLibrary), savedLibrary.id);
  reconnect.hidden = true;
  setLibraryHidden(readEditorPreference('library-hidden') === true);
});
byId('temporary-library').hidden = canWriteFolder;
byId('temporary-library').onclick = () => run(async () => {
  if (await canLeave()) await openLibrary(new Library());
});
byId('refresh').disabled = true;
byId('refresh').onclick = () => run(refresh);
byId('browse').onclick = async () => {
  if (busy) return;
  try {
    if (!await canLeave()) return;
  } catch (error) {
    report(error.message, true);
    return;
  }
  if (!canWriteFolder) {
    folderInput.click();
    return;
  }
  return run(async () => {
    try {
      const directory = await window.showDirectoryPicker({ id: 'crosspoint-study', ...libraryPermission });
      const sameDirectory = await savedLibrary?.directory.isSameEntry(directory).catch(() => false);
      const next = { directory, id: sameDirectory ? savedLibrary.id : crypto.randomUUID() };
      await openLibrary(new Library(next), next.id);
      savedLibrary = next;
      reconnect.hidden = true;
      try {
        await rememberDirectory(next);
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
    if (!await canLeave()) return;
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
    if (!await canLeave()) return;
    const text = await library.read(`${book}/${next}`);
    showFile(next, text);
  });
};
cards.onchange = () => {
  const next = cards.value;
  const select = () => {
    cards.value = next;
    const { block } = cardList[Number(next)];
    selectPreviewCard();
    if (!source.hidden) {
      source.focus();
      source.setSelectionRange(block.index, block.index + block[0].length);
    }
  };
  if (!hasCardDraft()) {
    select();
    return;
  }
  cards.value = String(cardList.indexOf(cardEdit.item));
  run(async () => {
    if (await resolveEditorDraft()) select();
  });
};
deviceMode.onchange = () => {
  const next = deviceMode.value;
  if (!hasCardDraft()) {
    updateCards(true, next);
    focusDeviceViewport();
    return;
  }
  deviceMode.value = 'card';
  run(async () => {
    if (await resolveEditorDraft()) updateCards(true, next);
  }).then(focusDeviceViewport);
};
byId('device-back').onclick = closePreview;
byId('device-flip').onclick = flipPreview;
byId('device-previous').onclick = () => movePreview(-1);
byId('device-next').onclick = () => movePreview(1);
byId('open-card-preview').onclick = () => {
  if (indexDraft && !indexDraft.deck) {
    const index = Math.max(0, indexDraft.chapters.findIndex(({ id }) => id === indexChapter.value));
    openChapterMenu(undefined, index);
  } else selectPreviewCard();
  deviceViewport.focus();
};
byId('zoom-out').onclick = () => stepZoom(-1);
byId('zoom-in').onclick = () => stepZoom(1);
zoomFit.onclick = () => {
  fitPreview = true;
  fitDevice();
};
zoomLevel.onchange = () => {
  fitPreview = false;
  setZoom(Number(zoomLevel.value));
  focusDeviceViewport();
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
function releasePreviewKeys() {
  for (const button of pressedKeys.values()) button.removeAttribute('data-pressed');
  pressedKeys.clear();
  for (const [key, edge] of edgeKeys) edge.finish(key, false);
  updateKeyboardStatus();
}
byId('device-preview').onclick = (event) => {
  if (!event.target.closest('select')) focusDeviceViewport();
};
deviceViewport.onfocus = updateKeyboardStatus;
deviceViewport.onblur = releasePreviewKeys;
window.addEventListener('focus', updateKeyboardStatus);
window.addEventListener('blur', releasePreviewKeys);
new ResizeObserver(fitDevice).observe(deviceViewport);
window.addEventListener('resize', fitDevice);
setZoom(zoom);
source.oninput = () => {
  if (indexDraft) {
    try {
      indexDraft = readIndex(currentText());
      indexError = undefined;
      syncIndexForm(indexChapter.value);
      refreshIndexPreview();
      report('');
    } catch (error) {
      indexError = error.message;
      report(indexError, true);
    }
    updateSaveButton();
    return;
  }
  updateCards();
};
bookTitleInput.oninput = () => {
  try {
    const text = editIndexTitle(currentText(), bookTitleInput.value);
    indexDraft = readIndex(text);
    indexError = undefined;
    source.value = text;
    refreshIndexPreview();
    report('');
  } catch (error) {
    indexError = error.message;
    report(indexError, true);
  }
  updateSaveButton();
};
indexChapter.onchange = () => {
  if (hasChapterDialogDraft() && !window.confirm('Discard changes to this chapter?')) {
    indexChapter.value = indexChapter.dataset.selected;
    return;
  }
  editingIndexChapter = indexChapter.value;
  selectIndexChapter(indexChapter.value);
  editChapterInitial = chapterFormSnapshot();
  byId('edit-chapter-error').textContent = '';
  syncChapterContext();
  syncEditChapterActions();
};
indexForm.oninput = (event) => {
  if (event.target === indexChapter) return;
  byId('edit-chapter-error').textContent = '';
  if (['src', 'flashcards', 'quiz'].includes(event.target.name)) syncEditChapterActions();
};
indexForm.onsubmit = (event) => {
  event.preventDefault();
  try {
    const data = new FormData(indexForm);
    const id = indexChapter.value;
    const text = editIndexChapter(currentText(), id, {
      title: data.get('chapterTitle'), src: data.get('src'),
      ...(indexDraft.deck ? {} : { flashcards: data.get('flashcards'), quiz: data.get('quiz') }),
    });
    indexDraft = readIndex(text);
    source.value = text;
    syncIndexForm(id);
    refreshIndexPreview();
    updateSaveButton();
    editChapterDialog.close();
    report('Chapter updated in the draft. Use Save Index to keep it.');
  } catch (error) {
    byId('edit-chapter-error').textContent = error.message;
  }
};
cardForm.oninput = (event) => {
  cardEdit.fields[event.target.name] = event.target.value;
  renderCard();
};
cardForm.onsubmit = (event) => {
  event.preventDefault();
  byId('save').click();
};
byId('edit-front').onclick = () => {
  if (showingBack) flipPreview();
};
byId('edit-back').onclick = () => {
  if (!showingBack) flipPreview();
};
async function saveActiveFile() {
  if (indexDraft && indexError) throw new Error(indexError);
  if (hasCardDraft()) {
    await saveCard();
    return;
  }
  const text = currentText();
  await library.save(book, activeFile, text, original);
  if (activeFile === 'index.md') showIndex(readIndex(text));
  showFile(activeFile, text, false);
  if (library.directory) {
    if (activeFile === 'index.md') notifySave('Index saved.');
    else report('File saved.');
  } else downloadFile(text);
}
byId('save').onclick = () => run(saveActiveFile);
editChapterDialog.onclose = () => {
  const id = editingIndexChapter;
  editingIndexChapter = undefined;
  if (!bookIndex) return;
  syncChapterContext();
  const buttons = [...document.querySelectorAll('[data-chapter-edit]')];
  (buttons.find((button) => button.dataset.chapterEdit === id) ??
    buttons.find((button) => button.dataset.chapterEdit === indexChapter.value))?.focus();
};
function removeChapterFromDraft() {
  try {
    const id = indexChapter.value;
    const position = indexDraft.chapters.findIndex((chapter) => chapter.id === id);
    const text = removeIndexChapter(currentText(), id);
    indexDraft = readIndex(text);
    source.value = text;
    const next = indexDraft.chapters[Math.min(position, indexDraft.chapters.length - 1)];
    const selected = syncIndexForm(next.id);
    if (chapterMenu?.chapter?.id === id) openChapterMenu(undefined, selected);
    else refreshIndexPreview();
    updateSaveButton();
    editChapterDialog.close();
    report('Chapter removed from the draft. Use Save Index to keep it.');
  } catch (error) {
    byId('edit-chapter-error').textContent = error.message;
  }
}
byId('remove-chapter').onclick = removeChapterFromDraft;
byId('cancel-editing-chapter').onclick = () => editChapterDialog.close();
byId('add-chapter').onclick = () => {
  if (indexError) return;
  addChapterDialog.showModal();
};
byId('cancel-chapter').onclick = () => addChapterDialog.close();
addChapterDialog.onclose = () => {
  newChapterForm.reset();
  customChapterId = false;
  byId('new-chapter-path').textContent = '';
  byId('add-chapter-error').textContent = '';
};
newChapterForm.oninput = (event) => {
  const title = newChapterForm.elements.namedItem('title').value.trim();
  const id = newChapterForm.elements.namedItem('id');
  if (event.target === id) customChapterId = Boolean(id.value);
  if (!customChapterId) id.value = title ? suggestChapterId(title, indexDraft.chapters.map((chapter) => chapter.id)) : '';
  const paths = [['reading', 'read'], ['flashcards', 'flashcards'], ['quiz', 'quiz']];
  byId('new-chapter-path').textContent = id.value ? paths.filter(([field]) => newChapterForm.elements.namedItem(field).checked)
    .map(([, name]) => chapterContentPath(id.value, name)).join('\n') : '';
};
newChapterForm.onsubmit = (event) => {
  event.preventDefault();
  try {
    if (indexError) throw new Error(indexError);
    const data = new FormData(event.target);
    const id = data.get('id');
    const text = appendChapter(currentText(), id, data.get('title'), {
      reading: data.has('reading'), flashcards: data.has('flashcards'), quiz: data.has('quiz'),
    });
    source.value = text;
    indexDraft = readIndex(text);
    const selected = syncIndexForm(id);
    editingIndexChapter = undefined;
    openChapterMenu(undefined, selected);
    addChapterDialog.close();
    report('Chapter added to the draft. Use Save Index, then open and save the chapter files.');
  } catch (error) {
    byId('add-chapter-error').textContent = error.message;
  }
};
window.addEventListener('beforeunload', (event) => {
  if (dirty() || hasCardDraft() || hasChapterDialogDraft()) event.preventDefault();
});
window.addEventListener('popstate', (event) => {
  pendingHistoryEntry = event.state?.crossStudy;
  processBrowserHistory();
});
run(async () => {
  showLibraryStatus(await refresh());
  if (!canWriteFolder) return;
  const stored = await recallDirectory().catch(() => undefined);
  if (!stored) return;
  savedLibrary = stored.directory ? stored : { directory: stored, id: crypto.randomUUID() };
  if (!stored.directory) await rememberDirectory(savedLibrary).catch(() => {});
  reconnect.textContent = `Reconnect ${savedLibrary.directory.name}`;
  reconnect.hidden = false;
  if (await savedLibrary.directory.queryPermission(libraryPermission) === 'granted') {
    await openLibrary(new Library(savedLibrary), savedLibrary.id);
    reconnect.hidden = true;
  } else {
    if (byId('library-panel').hidden) setLibraryHidden(false);
    report(`Reconnect ${savedLibrary.directory.name} to continue.`);
  }
});
