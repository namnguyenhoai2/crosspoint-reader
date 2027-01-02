import { appendChapter, appendStudyItem, chapterContentPath, editIndexChapter, editIndexTitle, findStudyItems, readIndex, readQuiz, removeIndexChapter, removeStudyItem, suggestBookId, suggestChapterId } from './format.js';
import { cardFieldErrors, cardFields, replaceCard } from './card-editor.js';
import { quizFieldErrors, quizFields, quizPreviewText, replaceQuiz } from './quiz-editor.js';
import { Library } from './library.js';
import { formatMarkdownSelection } from './markdown-edit.js';
import { markdownHighlightTokens } from './markdown-highlight.js';
import { readingBlocks, readingInlineTokens } from './reading-markdown.js';
import { readEditorPreference, recallAddedBooks, recallDirectory, rememberAddedBooks, rememberDirectory, writeEditorPreference } from './library-preferences.js';

const byId = (id) => document.getElementById(id);
const source = byId('source');
const sourceEditor = byId('source-editor');
const sourceHighlight = byId('source-highlight');
const readingFormat = byId('reading-format');
const readingHeadingOptions = byId('reading-heading-options');
const breadcrumbs = byId('editor-breadcrumbs');
const deviceScreen = byId('device-screen');
const deviceViewport = byId('device-viewport');
const deviceFocus = byId('device-focus');
const deviceMode = byId('device-mode');
const zoomLevel = byId('zoom-level');
const zoomCustom = byId('zoom-custom');
const zoomFit = byId('zoom-fit');
const readingPage = byId('device-reading');
const readingSync = byId('device-reading-sync');
const sourceMeasure = document.createElement('div');
sourceMeasure.className = 'reading-source-measure';
sourceMeasure.setAttribute('aria-hidden', 'true');
const deviceKeys = [...deviceScreen.querySelectorAll('.device-keys button')];
const inputKeys = [...byId('device-input').querySelectorAll('button')];
const cardForm = byId('card-form');
const quizForm = byId('quiz-form');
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
let bookLibrary;
let addedBookId;
let addedBooks = [];
let savedLibrary;
let libraryId;
const libraryPermission = { mode: 'readwrite' };
let activeFile;
let activeFileMode;
let original;
let busy = false;
let notificationTimer;
let cardList = [];
let selectedItemIndex = 0;
let itemEdit;
let showingBack = false;
let chosenAnswer;
let readingIndex = 0;
let readingAnchor;
let readingScrollFrame;
let measuredSource;
let highlightedSource;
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

function notifySave(message, error = false) {
  const notification = byId('save-notification');
  window.clearTimeout(notificationTimer);
  notification.dataset.error = error;
  notification.textContent = message;
  notificationTimer = window.setTimeout(() => {
    notification.textContent = '';
  }, error ? 6000 : 3500);
}

async function run(action) {
  if (busy) return;
  busy = true;
  document.querySelector('main').inert = true;
  try {
    await action();
  } catch (error) {
    notifySave(error.message, true);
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

function hasItemDraft() {
  return Boolean(itemEdit && (itemEdit.isNew ||
    Object.keys(itemEdit.fields).some((key) => itemEdit.fields[key] !== itemEdit.original[key])));
}

async function resolveEditorDraft(includeFile = false) {
  const item = hasItemDraft();
  if (!item && !(includeFile && dirty())) return true;
  const dialog = byId('editor-draft-dialog');
  dialog.returnValue = 'stay';
  const target = item ? (itemEdit.type === 'quiz' ? 'Question' : 'Card') : indexDraft ? 'Index' : 'File';
  byId('editor-draft-title').textContent = `Save changes to this ${target.toLowerCase()}?`;
  const save = byId('save-and-continue');
  save.textContent = saveLabel(target);
  save.disabled = Boolean(indexError);
  const result = new Promise((resolve) => dialog.addEventListener('close', () => resolve(dialog.returnValue), { once: true }));
  dialog.showModal();
  const choice = await result;
  if (choice === 'stay') return false;
  if (choice === 'save') await saveActiveFile();
  else if (item) discardItemDraft();
  else showFile(activeFile, original, false);
  return true;
}

function discardItemDraft() {
  const discarded = itemEdit;
  itemEdit = undefined;
  if (discarded.isNew) {
    cardList.pop();
    selectedItemIndex = discarded.previousIndex;
    updateCards(false, discarded.previousMode || undefined);
  } else renderCard();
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
    if (indexDraft.kind === 'quiz') return Boolean(data.get('title') || data.get('id'));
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
    button.setAttribute('aria-current', String(!addedBookId && button.dataset.bookName === book));
  }
  for (const button of byId('added-books').querySelectorAll('[data-book-id]')) {
    button.setAttribute('aria-current', String(button.dataset.bookId === addedBookId));
  }
}

function bookIcon(kind) {
  return kind === 'flashcards' ? 'playing-cards-fan' : kind === 'quiz' ? 'file-text' : 'book';
}

function libraryBookButton(name, title, kind, status) {
  const button = document.createElement('button');
  button.type = 'button';
  button.className = 'with-icon library-book';
  button.title = name;
  const label = document.createElement('span');
  label.append(title);
  if (status) label.append(status);
  button.append(studyIcon(bookIcon(kind)), label);
  return button;
}

function renderAddedBooks() {
  byId('added-books-panel').hidden = !addedBooks.length && byId('add-book-folder').hidden;
  byId('add-book-folder-hint').hidden = Boolean(addedBooks.length) || byId('add-book-folder').hidden;
  byId('added-books').replaceChildren(...addedBooks.map((record) => {
    const row = document.createElement('div');
    row.className = 'added-book-row';
    const reconnect = document.createElement('span');
    reconnect.className = 'added-book-reconnect';
    reconnect.textContent = 'Reconnect';
    reconnect.hidden = true;
    const open = libraryBookButton(record.directory.name, record.title, record.kind, reconnect);
    open.dataset.bookId = record.id;
    record.directory.queryPermission(libraryPermission).then((permission) => {
      reconnect.hidden = permission === 'granted';
    }).catch(() => {});
    open.onclick = () => run(async () => {
      if (!await canLeave()) return;
      const permission = await record.directory.requestPermission(libraryPermission);
      reconnect.hidden = permission === 'granted';
      if (!reconnect.hidden) {
        throw new Error('Access was not granted. Select the book again to reconnect.');
      }
      await openBook(record.directory.name, undefined, undefined, record);
    });
    const options = document.createElement('details');
    options.className = 'added-book-options';
    options.setAttribute('name', 'added-book-options');
    const summary = document.createElement('summary');
    summary.setAttribute('aria-label', `Options for ${record.title}`);
    summary.textContent = '⋯';
    options.onkeydown = (event) => {
      if (event.key !== 'Escape' || !options.open) return;
      event.preventDefault();
      options.open = false;
      summary.focus();
    };
    const remove = document.createElement('button');
    remove.type = 'button';
    remove.textContent = 'Remove from Library';
    remove.setAttribute('aria-label', `Remove ${record.title} from Library`);
    remove.onclick = async () => {
      let removed = false;
      await run(async () => {
        if (addedBookId === record.id) {
          if (!await canLeave()) return;
          clearWorkspace();
        }
        await updateAddedBooks(addedBooks.filter(({ id }) => id !== record.id));
        removed = true;
      });
      if (removed) byId('add-book-folder').focus();
    };
    options.append(summary, remove);
    row.append(open, options);
    return row;
  }));
  updateBookButtons();
}

async function updateAddedBooks(records) {
  addedBooks = records;
  renderAddedBooks();
  try {
    await rememberAddedBooks(records);
  } catch {
    notifySave('This browser could not remember changes to Added Books.', true);
  }
}

async function refresh(data) {
  const currentLibrary = library;
  data ??= { root: currentLibrary?.name, books: currentLibrary ? await currentLibrary.books() : [] };
  const items = await Promise.all(data.books.map(async (name) => {
    const index = await currentLibrary.read(`${name}/index.md`).then(readIndex).catch(() => undefined);
    const button = libraryBookButton(name, index?.title ?? name, index?.kind);
    button.dataset.bookName = name;
    button.onclick = () => run(async () => {
      if (await canLeave()) await openBook(name);
    });
    return button;
  }));
  if (currentLibrary !== library) return data;
  byId('library').textContent = data.root ?? '';
  byId('library-folder').hidden = !currentLibrary?.directory;
  byId('browse').hidden = Boolean(currentLibrary?.directory);
  byId('choose-library-hint').hidden = Boolean(data.root);
  byId('library-books-panel').hidden = !data.root;
  byId('create-tools').hidden = !data.root;
  byId('books').replaceChildren(...items);
  updateBookButtons();
  return data;
}

function showLibraryStatus({ root, books }) {
  report(addedBooks.length ? 'Choose a book or deck.' : !root ? 'Choose a library folder to get started.' : books.length
    ? 'Choose a book or deck.' : 'Your library is empty. Create a book or deck, or copy a folder with an index.md file into the library.');
}
function showIndex(index) {
  bookIndex = index;
}

function chapterForFile(file) {
  if (!file) return undefined;
  return bookIndex.chapters.find(({ src, flashcards, quiz }) => [src, flashcards, quiz].includes(file));
}

async function openBook(name, preferredFile, preferredChapter, addedBook) {
  const selectedLibrary = addedBook ? new Library({ directory: addedBook.directory, singleBook: true }) : library;
  const indexText = await selectedLibrary.read(`${name}/index.md`);
  if (indexText === null) throw new Error('The book index is missing.');
  const index = readIndex(indexText);
  const listed = Boolean(preferredFile) &&
    index.chapters.some(({ src, flashcards, quiz }) => [src, flashcards, quiz].includes(preferredFile));
  const file = listed ? preferredFile : 'index.md';
  const text = file === 'index.md' ? indexText : await selectedLibrary.read(`${name}/${file}`);
  bookLibrary = selectedLibrary;
  addedBookId = addedBook?.id;
  showIndex(index);
  book = name;
  byId('workspace').hidden = false;
  showFile(file, text, true, preferredChapter);
  updateBookButtons();
}

function showFile(file, text, resetCard = true, preferredChapter) {
  itemEdit = undefined;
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
  const chapter = chapterForFile(file);
  activeFileMode = !chapter ? undefined : file === chapter.src ? (bookIndex.deck ? 'cards' : 'reading')
    : file === chapter.flashcards ? 'cards' : 'quiz';
  original = text;
  source.value = text ?? '';
  updateCards(resetCard);
  if (indexDraft) {
    const selected = syncIndexForm(preferredChapter ?? (!resetCard ? indexChapter.value : undefined));
    if (!resetCard && chapterMenu?.chapter) refreshIndexPreview();
    else openChapterMenu(undefined, selected);
  }
  report(text === null ? 'This file is missing. Select Save File to create it.' : '');
  if (libraryId && !addedBookId) writeEditorPreference(`open-file:${libraryId}`, { book, file });
  if (resetCard) rememberScreen(file);
}

function updateCards(reset = false, requestedMode) {
  if (reset) chapterMenu = undefined;
  const items = findStudyItems(source.value);
  const fileMode = activeFileMode;
  const modes = [];
  if (fileMode === 'reading' && source.value.trim()) modes.push(['Reading', 'reading']);
  if (items.some(({ block }) => block[2] === 'card')) modes.push(['Cards', 'card']);
  if (items.some(({ block }) => block[2] === 'quiz')) modes.push(['Quiz', 'quiz']);
  const previousMode = deviceMode.value;
  const mode = requestedMode ?? (!reset && modes.some(([, value]) => value === previousMode) ? previousMode
    : (fileMode === 'quiz' && modes.some(([, value]) => value === 'quiz') ? 'quiz' : modes[0]?.[1]));
  deviceMode.replaceChildren(...modes.map(([label, value]) => option(label, value)));
  deviceMode.value = mode ?? '';
  const previous = reset || mode !== previousMode ? undefined : cardList[selectedItemIndex];
  cardList = mode === 'card' || mode === 'quiz' ? items.filter(({ block }) => block[2] === mode) : [];
  const selected = previous && (cardList.find(({ id, block }) => id === previous.id && block.index === previous.block.index) ??
    cardList.find(({ id }) => id && id === previous.id) ??
    cardList.find(({ block }) => source.selectionStart >= block.index && source.selectionStart <= block.index + block[0].length));
  byId('device-preview').hidden = !mode && (!bookIndex || bookIndex.deck);
  selectedItemIndex = selected ? cardList.indexOf(selected) : 0;
  if (!selected) {
    showingBack = false;
    chosenAnswer = undefined;
    lastRating = undefined;
    if (reset || mode !== previousMode) setPreviewOpen(true);
  }
  if (reset || mode !== previousMode) {
    readingIndex = 0;
    readingAnchor = undefined;
    sourceMeasure.remove();
    sourceMeasure.replaceChildren();
    measuredSource = undefined;
  }
  if (!mode && !chapterMenu) setPreviewOpen(false);
  renderCard();
}

function renderCard() {
  syncItemNavigation();
  syncItemEditor();
  byId('device-chapter-menu').hidden = !chapterMenu;
  deviceMode.hidden = Boolean(chapterMenu) || deviceMode.options.length < 2;
  byId('device-ipa-mode').hidden = Boolean(chapterMenu) || deviceMode.value !== 'card';
  readingSync.hidden = Boolean(chapterMenu) || deviceMode.value !== 'reading';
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
  let card = cardList[selectedItemIndex];
  if (!card) return;
  if (itemEdit?.item === card && hasItemDraft()) {
    try {
      card = findStudyItems(editedItemText(card.block[0], 0), itemEdit.type)[0] ?? card;
    } catch {
      // Keep the saved preview while a field is temporarily invalid.
    }
  }
  const block = card.block[0].replace(/\r\n/g, '\n');
  const section = (name) => block.match(new RegExp(`^<cp-${name}>[^\\S\\n]*\\n([\\s\\S]*?)^</cp-${name}>`, 'm'))?.[1].trim() ?? '';
  const side = showingBack ? 'back' : 'front';
  const attribute = (name) => card.block[3].match(new RegExp(`(?:^|\\s)${name}="([^"]*)"`))?.[1] ?? '';
  const ipaMode = byId('device-ipa-mode').value;
  const ipa = ipaMode === 'both' || ipaMode === (showingBack ? 'back' : 'front') ? attribute('ipa') : '';
  const exampleBlock = /^<cp-example>[^\S\n]*\n([\s\S]*?)^<\/cp-example>[^\S\n]*$/m;
  const body = section(side);
  const content = byId('device-content');
  content.dataset.quiz = deviceMode.value === 'quiz';
  byId('device-face').dataset.back = showingBack;
  byId('device-count').textContent = `${selectedItemIndex + 1} / ${cardList.length}`;
  byId('device-pos').textContent = showingBack ? attribute('pos') : '';
  content.setAttribute('aria-label', showingBack ? 'Back of card' : 'Front of card');
  content.replaceChildren();
  const paragraph = (value, className = '') => {
    const node = document.createElement('p');
    node.className = className;
    node.textContent = value;
    content.append(node);
    return node;
  };
  const previous = selectedItemIndex > 0;
  const next = selectedItemIndex < cardList.length - 1;
  if (deviceMode.value === 'quiz') {
    const draft = itemEdit?.isNew && itemEdit.type === 'quiz' ? itemEdit.fields : undefined;
    const quiz = draft ? {
      ...draft, choices: [...'ABCD'].map((letter) => draft[letter]),
      correct: draft.answer ? 'ABCD'.indexOf(draft.answer) : -1,
    } : readQuiz(card);
    byId('question-position').textContent = `Question ${selectedItemIndex + 1} / ${cardList.length}`;
    byId('question-text').textContent = quiz.question;
    byId('device-flip').textContent = showingBack ? 'Hold: Show question' : 'Hold: Show answer';
    if (showingBack) {
      if (chosenAnswer !== undefined && quiz.correct >= 0) paragraph(chosenAnswer === quiz.correct ? 'Correct' : 'Incorrect');
      if (quiz.correct >= 0) paragraph(`${'ABCD'[quiz.correct]}. ${quiz.choices[quiz.correct]}`, 'device-choice');
      if (quiz.explanation) appendQuizText(paragraph('', 'device-quiz-explanation'), quiz.explanation);
      if (quiz.explanationImage) appendDeviceImage(content, quiz.explanationImage, quiz.explanationAlt || quiz.explanationImage.split('/').at(-1));
    } else {
      if (quiz.question) appendQuizText(paragraph('', 'device-quiz-question'), quiz.question);
      if (quiz.questionImage) appendDeviceImage(content, quiz.questionImage, quiz.questionAlt || quiz.questionImage.split('/').at(-1));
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
        appendDeviceImage(content, image[2], image[1]);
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

function appendDeviceImage(content, path, alt, onload) {
  const node = document.createElement('img');
  node.alt = alt || 'Cannot open image';
  content.append(node);
  const showAlt = () => {
    const label = document.createElement('span');
    label.textContent = node.alt;
    node.replaceWith(label);
  };
  bookLibrary.image(book, path).then((file) => {
    if (!node.isConnected) return;
    if (!file) {
      showAlt();
      return;
    }
    const url = URL.createObjectURL(file);
    node.onload = () => {
      URL.revokeObjectURL(url);
      if (node.isConnected) onload?.();
    };
    node.onerror = () => {
      URL.revokeObjectURL(url);
      showAlt();
    };
    node.src = url;
  }).catch(showAlt);
}

function appendQuizText(node, markdown) {
  appendInlineMarkdown(node, quizPreviewText(markdown));
}

function appendInlineMarkdown(node, text) {
  for (const token of readingInlineTokens(text)) {
    if (!token.type) {
      node.append(token.text);
      continue;
    }
    const styled = document.createElement(token.type === 'strong-em' ? 'strong' : token.type);
    if (token.type === 'code') styled.textContent = token.text;
    else if (token.type === 'strong-em') {
      const emphasis = document.createElement('em');
      appendInlineMarkdown(emphasis, token.text);
      styled.append(emphasis);
    } else appendInlineMarkdown(styled, token.text);
    node.append(styled);
  }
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
  const rows = readingBlocks(source.value).map(({ type, line, text, path, marker, depth }) => {
    const row = document.createElement(type === 'rule' ? 'hr' : ['image', 'break'].includes(type) ? 'div' : 'p');
    row.className = `reading-${type}`;
    row.dataset.sourceLine = line;
    if (type === 'image') appendDeviceImage(row, path, text, showReadingPage);
    else if (type === 'break') row.setAttribute('aria-hidden', 'true');
    else if (type === 'code') row.textContent = text;
    else if (type === 'list') {
      row.style.setProperty('--reading-depth', Math.min(depth, 6));
      const label = document.createElement('span');
      label.textContent = marker;
      const content = document.createElement('span');
      appendInlineMarkdown(content, text);
      row.append(label, content);
    } else if (type !== 'rule') {
      if (type === 'quote') row.style.setProperty('--reading-depth', Math.min(depth, 6));
      appendInlineMarkdown(row, text.replace(/!\[([^\]]*)\]\([^)]+\)/g, '$1'));
    }
    return row;
  });
  if (rows.some((row) => row.classList.contains('reading-break'))) {
    const end = document.createElement('div');
    end.className = 'reading-end';
    end.setAttribute('aria-hidden', 'true');
    rows.push(end);
  }
  readingPage.replaceChildren(...rows);
  showReadingPage();
}

function syncReadingCursor() {
  if (readingSync.value !== 'click' || readingSync.hidden || deviceViewport.hidden) return;
  if (source.selectionStart !== source.selectionEnd) return;
  readingAnchor = source.value.slice(0, source.selectionStart).split('\n').length - 1;
  showReadingPage();
}

function syncReadingScroll() {
  if (readingSync.value !== 'scroll' || readingSync.hidden || deviceViewport.hidden || !source.clientWidth) return;
  const style = getComputedStyle(source);
  Object.assign(sourceMeasure.style, {
    width: `${source.clientWidth - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight)}px`,
    font: style.font,
    letterSpacing: style.letterSpacing,
    tabSize: style.tabSize,
  });
  if (!sourceMeasure.isConnected) document.body.append(sourceMeasure);
  if (measuredSource !== source.value) {
    measuredSource = source.value;
    const lines = document.createDocumentFragment();
    for (const line of measuredSource.split('\n')) {
      const row = document.createElement('div');
      row.textContent = line || '\u200b';
      lines.append(row);
    }
    sourceMeasure.replaceChildren(lines);
  }
  let low = 0;
  let high = sourceMeasure.childElementCount - 1;
  while (low < high) {
    const middle = Math.floor((low + high) / 2);
    const row = sourceMeasure.children[middle];
    if (row.offsetTop + row.offsetHeight <= source.scrollTop) low = middle + 1;
    else high = middle;
  }
  readingAnchor = low;
  showReadingPage();
}

function showReadingPage(step = 0) {
  const height = readingPage.clientHeight;
  if (!height) return false;
  let lastBreak = 0;
  for (const row of readingPage.querySelectorAll('.reading-break')) {
    const remainder = row.offsetTop % height;
    const gap = remainder ? height - remainder : 0;
    row.style.height = `${gap}px`;
    lastBreak = row.offsetTop + gap;
  }
  const end = readingPage.querySelector('.reading-end');
  if (end) end.style.height = `${lastBreak ? Math.max(0, lastBreak + height - end.offsetTop) : 0}px`;
  const maxTop = readingPage.scrollHeight - height;
  const previousTop = readingPage.scrollTop;
  if (readingAnchor !== undefined && !step) {
    const rows = [...readingPage.querySelectorAll('[data-source-line]:not(.reading-break)')];
    const row = rows.find((entry) => Number(entry.dataset.sourceLine) >= readingAnchor) ?? rows.at(-1);
    const centerOffset = row && readingSync.value === 'click' ? (row.offsetHeight - height) / 2 : 0;
    readingPage.scrollTop = (row?.offsetTop ?? 0) + centerOffset;
  } else {
    if (readingAnchor !== undefined) {
      readingIndex = step > 0 ? Math.floor(previousTop / height) : Math.ceil(previousTop / height);
      readingAnchor = undefined;
    }
    readingIndex = Math.max(0, Math.min(readingIndex + step, Math.ceil(maxTop / height)));
    readingPage.scrollTop = readingIndex * height;
  }
  const previous = readingPage.scrollTop > 0;
  const next = readingPage.scrollTop < maxTop - 1;
  setDeviceKeys(['Back', '', previous ? 'Prev' : '', next ? 'Next' : ''], navigationActions(), previous, next);
  return readingPage.scrollTop !== previousTop;
}

function setPreviewOpen(open) {
  deviceViewport.hidden = !open;
  deviceFocus.disabled = !open;
  byId('device-input').hidden = !open;
  const indexPreview = Boolean(indexDraft);
  const reopen = byId('open-card-preview');
  reopen.textContent = indexPreview ? 'Open Index' : 'Open card';
  reopen.hidden = open || (!deviceMode.value && !indexPreview);
  syncItemNavigation();
  syncItemToolbar();
  updateKeyboardStatus();
}

function syncItemNavigation() {
  const mode = deviceMode.value;
  byId('question-context').hidden = Boolean(chapterMenu) || deviceViewport.hidden || !cardList.length || mode !== 'quiz';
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
  if (dirty() || hasItemDraft()) {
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
  const chapter = bookIndex?.chapters.find(({ src, flashcards, quiz }) =>
    [src, flashcards, quiz].includes(activeFile));
  if (chapter) {
    if (bookIndex.deck) return openChapterFile('index.md', chapter.id);
    if (chapter.flashcards || chapter.quiz) openChapterMenu(chapter);
    else openChapterMenu(undefined, bookIndex.chapters.indexOf(chapter));
    deviceViewport.focus();
    return;
  }
  setPreviewOpen(false);
  syncEditorBreadcrumbs();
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
  return selectStudyItem(selectedItemIndex + step);
}

function openChapterMenu(chapter, index = 0) {
  const chapters = (indexDraft ?? bookIndex).chapters;
  const rows = chapter
    ? chapterContentOptions(chapter).filter(({ path }) => path).map(({ label, path: file, icon }) => ({ label, file, icon }))
    : chapters.map((entry) => ({ label: entry.title, chapter: entry }));
  chapterMenu = { chapter, index, rows };
  byId('device-preview').hidden = false;
  setPreviewOpen(true);
  renderCard();
  rememberScreen('index.md', chapter?.id);
}

function rememberScreen(file, chapter) {
  const locationId = addedBookId ?? historyLibraryId;
  if (restoringHistory || !locationId || history.state?.crossStudy?.position !== activeHistoryEntry.position) return;
  const route = { library: locationId, book, file, chapter };
  const previous = activeHistoryEntry.route;
  if (previous?.library === route.library && previous.book === route.book && previous.file === route.file &&
      previous.chapter === route.chapter) return;
  activeHistoryEntry = { position: activeHistoryEntry.position + 1, route };
  history.pushState({ crossStudy: activeHistoryEntry }, '');
}

async function restoreScreen(route) {
  const addedBook = addedBooks.find(({ id }) => id === route?.library);
  if (!route?.book || (!addedBook && (!library || route.library !== historyLibraryId))) {
    clearWorkspace();
    showLibraryStatus(await refresh());
    return;
  }
  if (addedBook && await addedBook.directory.queryPermission(libraryPermission) !== 'granted') {
    clearWorkspace();
    report(`Select ${addedBook.title} in Added Books to reconnect.`);
    return;
  }
  await openBook(route.book, route.file, route.chapter, addedBook);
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
  return run(async () => {
    if (!await canLeave()) return;
    if (path !== 'index.md' && !chapterForFile(path)) {
      report('This file is no longer linked from Book Index.', true);
      return;
    }
    const text = await bookLibrary.read(`${book}/${path}`);
    showFile(path, text, true, preferredChapter);
  }).then(() => {
    if (!deviceViewport.hidden) deviceViewport.focus();
  });
}

function renderChapterMenu({ preserveLeftMenu = false } = {}) {
  const { chapter, index, rows } = chapterMenu;
  byId('device-card').hidden = true;
  byId('device-ipa-mode').hidden = true;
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
    if (icon) button.append(studyIcon(icon));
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
  const showChapterEdit = insideChapter || (indexDraft?.deck && !row?.chapter);
  const showHeading = showChapterEdit || !indexDraft;
  byId('selected-chapter-heading').hidden = !showHeading;
  const edit = byId('selected-chapter-edit');
  edit.replaceChildren(...(showChapterEdit ? [chapterEditButton(chapter)] : []));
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
    if (icon) button.append(studyIcon(icon));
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

function studyIcon(icon) {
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
  const kind = (indexDraft ?? bookIndex).kind;
  const quiz = { label: 'Quiz', field: 'quiz', path: chapter.quiz, icon: 'file-text' };
  if (kind === 'flashcards') return [{ label: 'Flashcards', field: 'src', path: chapter.src }];
  if (kind === 'quiz') return [quiz];
  return [
    { label: 'Read Chapter', field: 'src', path: chapter.src, icon: 'book-open' },
    { label: 'Flashcards', field: 'flashcards', path: chapter.flashcards, icon: 'playing-cards-fan' },
    quiz,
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
        byId('edit-chapter-error').textContent = 'Apply changes and save the index before opening the file.';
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
      const text = await bookLibrary.read(`${book}/index.md`);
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
  const chapter = chapterMenu?.chapter ?? (!chapterMenu ? chapterForFile(activeFile) : undefined);
  const chapters = (indexDraft ?? bookIndex).chapters;
  const chapterIndex = Math.max(0, chapters.findIndex(({ id }) => id === chapter?.id));
  const chapterHasMenu = chapter && !bookIndex.deck && Boolean(chapter.flashcards || chapter.quiz);
  const selectedId = chapter?.id ?? chapterMenu?.rows[chapterMenu.index]?.chapter?.id ?? indexChapter.value;
  const sections = [{
    label: (indexDraft ?? bookIndex).title,
    action: chapter || activeFile !== 'index.md' ? () => {
      if (!indexDraft) return openChapterFile('index.md', chapter?.id);
      openChapterMenu(undefined, chapterIndex);
      focusDeviceViewport();
    } : undefined,
    menuLabel: 'Book and chapter options',
    options: [
      ...chapters.map(({ id, title }) => ({ label: title, current: id === selectedId, action: () => openBreadcrumbChapter(id) })),
      { label: 'Book Images…', action: () => openBookImages() },
    ],
  }];

  if (chapter) {
    sections.push({
      label: chapter.title,
      action: !chapterMenu && chapterHasMenu ? () => openBreadcrumbChapter(chapter.id) : undefined,
      menuLabel: `Choose content in ${chapter.title}`,
      options: chapterContentOptions(chapter).filter(({ path }) => path).map(({ label, path }) => ({
        label, current: chapterMenu ? chapterMenu.rows[chapterMenu.index].file === path : activeFile === path,
        action: () => {
          if (chapterMenu || activeFile !== path) openChapterFile(path);
          else focusDeviceViewport();
        },
      })),
    });
    if (!chapterMenu) {
      const mode = deviceMode.value;
      const modeLabel = { reading: 'Read Chapter', card: 'Flashcards', quiz: 'Quiz' }[mode];
      const fileLabel = chapterContentOptions(chapter).find(({ path }) => path === activeFile)?.label ?? 'Read Chapter';
      const itemType = mode === 'quiz' ? 'question' : 'card';
      const options = !deviceViewport.hidden && (mode === 'card' || mode === 'quiz') ? cardList.map((item, index) => ({
        label: itemEdit?.isNew && itemEdit.item === item ? `New ${itemType}`
          : mode === 'quiz' ? `Question ${index + 1}` : item.id ?? `Card ${index + 1}`,
        current: index === selectedItemIndex,
        action: () => selectStudyItem(index, true),
      })) : [];
      sections.push({ label: modeLabel ?? fileLabel, menuLabel: `Jump to ${itemType}`, options });
    }
  }

  breadcrumbs.replaceChildren();
  for (const [index, { label, action, menuLabel, options }] of sections.entries()) {
    if (index) {
      const separator = document.createElement('span');
      separator.textContent = '›';
      separator.setAttribute('aria-hidden', 'true');
      breadcrumbs.append(separator);
    }
    const part = document.createElement('span');
    part.className = 'breadcrumb-part';
    const item = document.createElement(action ? 'button' : 'span');
    item.className = 'breadcrumb-label';
    item.textContent = label;
    if (index === 0) item.title = label;
    if (action) {
      item.type = 'button';
      item.classList.add('breadcrumb-link');
      item.onclick = action;
    }
    if (index === sections.length - 1) item.setAttribute('aria-current', 'page');
    part.append(item);
    if (options?.length) part.append(createBreadcrumbDropdown(menuLabel, options));
    breadcrumbs.append(part);
  }
}

function createBreadcrumbDropdown(label, options) {
  const dropdown = document.createElement('details');
  dropdown.className = 'breadcrumb-dropdown';
  const summary = document.createElement('summary');
  summary.textContent = '▾';
  summary.setAttribute('aria-label', label);
  summary.title = label;
  summary.onclick = () => closeBreadcrumbMenus(dropdown);
  const items = document.createElement('div');
  items.className = 'breadcrumb-options';
  for (const { label, current, action } of options) {
    const button = document.createElement('button');
    button.type = 'button';
    button.textContent = label;
    if (current) button.setAttribute('aria-current', 'true');
    button.onclick = () => {
      dropdown.open = false;
      summary.focus({ preventScroll: true });
      action();
    };
    items.append(button);
  }
  dropdown.append(summary, items);
  return dropdown;
}

function closeBreadcrumbMenus(except) {
  for (const dropdown of breadcrumbs.querySelectorAll('details[open]')) {
    if (dropdown !== except) dropdown.open = false;
  }
}

function openBreadcrumbChapter(id) {
  return run(async () => {
    if (!await canLeave()) return;
    const chapter = bookIndex.chapters.find((entry) => entry.id === id);
    if (!chapter) {
      report('This chapter is no longer in Book Index.', true);
      return;
    }
    if (!bookIndex.deck && (chapter.flashcards || chapter.quiz)) {
      openChapterMenu(chapter);
    } else {
      const text = await bookLibrary.read(`${book}/${chapter.src}`);
      showFile(chapter.src, text);
    }
  }).then(focusDeviceViewport);
}

document.addEventListener('click', (event) => {
  if (!breadcrumbs.contains(event.target)) closeBreadcrumbMenus();
  if (readingHeadingOptions.open && !readingHeadingOptions.contains(event.target)) readingHeadingOptions.open = false;
  for (const options of byId('added-books').querySelectorAll('.added-book-options[open]')) {
    if (!options.contains(event.target)) options.open = false;
  }
});
breadcrumbs.onkeydown = (event) => {
  const dropdown = event.target.closest('details[open]');
  if (event.key !== 'Escape' || !dropdown) return;
  event.preventDefault();
  dropdown.open = false;
  dropdown.querySelector('summary').focus();
};

function selectPreviewCard() {
  showingBack = false;
  chosenAnswer = undefined;
  lastRating = undefined;
  setPreviewOpen(true);
  renderCard();
}

function syncSourceHighlightScroll() {
  if (sourceHighlight.hidden) return;
  sourceHighlight.scrollTop = source.scrollTop;
  sourceHighlight.scrollLeft = source.scrollLeft;
}

function syncSourceHighlightBounds() {
  if (sourceHighlight.hidden) return;
  Object.assign(sourceHighlight.style, {
    top: `${source.clientTop}px`,
    left: `${source.clientLeft}px`,
    width: `${source.clientWidth}px`,
    height: `${source.clientHeight}px`,
  });
  syncSourceHighlightScroll();
}

function syncSourceHighlight() {
  const visible = !source.hidden && (activeFile === 'index.md' || activeFileMode === 'reading');
  sourceEditor.toggleAttribute('data-highlight', visible);
  sourceHighlight.hidden = !visible;
  if (!visible) {
    if (highlightedSource !== undefined) sourceHighlight.replaceChildren();
    highlightedSource = undefined;
    return;
  }
  if (highlightedSource !== source.value) {
    highlightedSource = source.value;
    const fragment = document.createDocumentFragment();
    for (const { type, text } of markdownHighlightTokens(highlightedSource)) {
      if (!type) {
        fragment.append(text);
        continue;
      }
      const span = document.createElement('span');
      span.className = `md-${type}`;
      span.textContent = text;
      fragment.append(span);
    }
    if (highlightedSource.endsWith('\n')) fragment.append('\u200b');
    sourceHighlight.replaceChildren(fragment);
  }
  syncSourceHighlightBounds();
}

function syncItemEditor() {
  const mode = deviceMode.value;
  const fileMode = activeFileMode;
  const supportsForm = (mode === 'quiz' && fileMode === 'quiz') || (mode === 'card' && fileMode === 'cards');
  const item = !chapterMenu && supportsForm && !dirty() ? cardList[selectedItemIndex] : undefined;
  if (item && itemEdit?.item !== item) {
    loadItemEditor(item, mode);
  }
  const editing = Boolean(item && itemEdit?.item === item);
  cardForm.hidden = !editing || mode !== 'card';
  quizForm.hidden = !editing || mode !== 'quiz';
  if (!quizForm.hidden) byId('question-context').hidden = true;
  const showIndexFields = Boolean(indexDraft && !chapterMenu?.chapter);
  indexEditor.hidden = !showIndexFields;
  byId('index-book-title-field').hidden = !showIndexFields;
  if (indexDraft && sourceEditor.parentElement !== indexEditor) indexEditor.append(sourceEditor);
  else if (!indexDraft && sourceEditor.parentElement === indexEditor) byId('source-position').after(sourceEditor);
  source.hidden = editing || Boolean(!indexDraft && chapterMenu && !dirty());
  sourceEditor.hidden = source.hidden;
  syncSourceHighlight();
  readingFormat.hidden = Boolean(chapterMenu) || source.hidden || fileMode !== 'reading';
  if (readingFormat.hidden) readingHeadingOptions.open = false;
  syncItemToolbar();
  updateSaveButton();
  if (!editing) return;
  const form = mode === 'quiz' ? quizForm : cardForm;
  for (const { dataset: { chooseImage: field } } of form.querySelectorAll('[data-choose-image]')) {
    const path = itemEdit.fields[field];
    const preview = byId(`${field}-preview`);
    if (preview.dataset.path !== path) {
      preview.dataset.path = path;
      preview.textContent = path ? '' : 'Choose image';
      if (path) appendDeviceImage(preview, path, path.split('/').at(-1));
    }
    byId(`${field}-remove`).hidden = !path;
  }
  syncItemFieldErrors(form);
  if (mode === 'quiz') {
    byId('quiz-front-fields').hidden = showingBack;
    byId('quiz-back-fields').hidden = !showingBack;
    byId('quiz-edit-front').setAttribute('aria-pressed', String(!showingBack));
    byId('quiz-edit-back').setAttribute('aria-pressed', String(showingBack));
    byId('editing-question').textContent = itemEdit.isNew ? 'New Question' : `Question ${selectedItemIndex + 1} / ${cardList.length}`;
    return;
  }
  byId('editing-card').textContent = itemEdit.isNew ? 'New Card' : `Card ${selectedItemIndex + 1} / ${cardList.length} · ${item.id ?? '(missing ID)'}`;
  byId('edit-front-fields').hidden = showingBack;
  byId('edit-back-fields').hidden = !showingBack;
  byId('edit-front').setAttribute('aria-pressed', String(!showingBack));
  byId('edit-back').setAttribute('aria-pressed', String(showingBack));
}

function itemFieldErrors() {
  const { type, fields, isNew } = itemEdit;
  return type === 'quiz' ? quizFieldErrors(fields) : cardFieldErrors(fields, isNew);
}

function syncItemFieldErrors(form) {
  for (const field of form.querySelectorAll('[aria-invalid]')) field.removeAttribute('aria-invalid');
  if (!itemEdit.validate) return;
  for (const name of itemFieldErrors().keys()) {
    const field = name === 'answer' ? byId('quiz-choices') : name === 'pos' ? byId('card-parts-of-speech')
      : form.querySelector(`[name="${name}"], [data-choose-image="${name}"]`);
    field?.setAttribute('aria-invalid', 'true');
  }
}

function loadItemEditor(item, type, draft = {}) {
  const form = type === 'quiz' ? quizForm : cardForm;
  const fields = type === 'quiz' ? quizFields(item) : cardFields(item);
  itemEdit = fields ? { item, type, original: fields, fields: { ...fields }, ...draft } : undefined;
  if (!itemEdit) return;
  if (type === 'quiz') form.reset();
  for (const preview of form.querySelectorAll('.quiz-image-preview')) delete preview.dataset.path;
  for (const [key, value] of Object.entries(fields)) {
    if (type === 'card' && key === 'pos') continue;
    const input = form.elements.namedItem(key);
    if (input && input.type !== 'file') input.value = value;
  }
  if (type === 'card') {
    const options = byId('card-parts-of-speech').querySelector('.part-of-speech-options');
    options.querySelectorAll('[data-custom-pos]').forEach((label) => label.remove());
    const parts = new Set(fields.pos.split(/[,;]/).map((part) => part.trim()).filter(Boolean));
    for (const checkbox of options.querySelectorAll('input')) checkbox.checked = parts.delete(checkbox.value);
    for (const part of parts) {
      const label = document.createElement('label');
      label.dataset.customPos = '';
      const checkbox = document.createElement('input');
      checkbox.type = 'checkbox';
      checkbox.name = 'pos';
      checkbox.value = part;
      checkbox.checked = true;
      label.append(checkbox, part);
      options.append(label);
    }
  }
}

function syncItemToolbar() {
  const mode = deviceMode.value;
  const navigating = !deviceViewport.hidden && cardList.length > 0 && (mode === 'card' || mode === 'quiz');
  const creating = activeFileMode === 'cards' || activeFileMode === 'quiz';
  const toolbar = byId('item-toolbar');
  toolbar.hidden = Boolean(chapterMenu) || !(navigating || creating);
  const fileActions = byId('editor-file-actions');
  const container = toolbar.hidden ? byId('editor-heading') : toolbar;
  if (fileActions.parentElement !== container) container.append(fileActions);
  byId('previous-item').disabled = !navigating || selectedItemIndex === 0;
  byId('next-item').disabled = !navigating || selectedItemIndex + 1 >= cardList.length;
  const add = byId('new-item');
  add.hidden = !creating;
  const remove = byId('delete-item');
  remove.hidden = !navigating;
  remove.disabled = dirty();
  remove.title = remove.disabled ? 'Save the file changes first' : '';
  byId('delete-item-label').textContent = itemEdit?.isNew ? 'Discard' : 'Delete';
}

function newStudyItem() {
  return run(async () => {
    if (!await canLeave()) return;
    const previousIndex = selectedItemIndex;
    const previousMode = deviceMode.value;
    const type = activeFileMode === 'quiz' ? 'quiz' : 'card';
    const id = crypto.randomUUID().replaceAll('-', '');
    const block = type === 'quiz' ? `<cp-quiz id="${id}" answer="">\n\n- A. \n- B. \n- C. \n- D. \n</cp-quiz>`
      : `<cp-card id="${id}">\n<cp-front>\n</cp-front>\n<cp-back>\n</cp-back>\n</cp-card>`;
    const [item] = findStudyItems(block, type);
    cardList = [...findStudyItems(currentText(), type), item];
    selectedItemIndex = cardList.length - 1;
    if (![...deviceMode.options].some(({ value }) => value === type)) deviceMode.append(option(type === 'quiz' ? 'Quiz' : 'Cards', type));
    deviceMode.value = type;
    loadItemEditor(item, type, { isNew: true, previousIndex, previousMode });
    byId('device-preview').hidden = false;
    selectPreviewCard();
    report('');
  }).then(() => {
    if (itemEdit?.isNew) (itemEdit.type === 'quiz' ? quizForm : cardForm).querySelector('textarea').focus({ preventScroll: true });
  });
}

function deleteStudyItem() {
  return run(async () => {
    const type = deviceMode.value;
    const index = selectedItemIndex;
    if (dirty() || !cardList[index] || (type !== 'quiz' && type !== 'card')) return;
    const target = type === 'quiz' ? 'Question' : 'Card';
    const isNew = itemEdit?.isNew;
    const verb = isNew ? 'Discard' : 'Delete';
    const dialog = byId('delete-item-dialog');
    byId('delete-item-title').textContent = `${verb} this ${target.toLowerCase()}?`;
    byId('confirm-delete-item').textContent = `${verb} ${target}`;
    byId('delete-item-description').textContent = isNew ? 'The new draft will be discarded.'
      : `Only this ${target.toLowerCase()} and any unsaved edits to it will be removed.`;
    dialog.returnValue = 'cancel';
    const choice = new Promise((resolve) => dialog.addEventListener('close', () => resolve(dialog.returnValue), { once: true }));
    dialog.showModal();
    if (await choice !== 'delete') return;
    if (isNew) {
      discardItemDraft();
      return;
    }
    const text = removeStudyItem(original, type, index);
    await bookLibrary.save(book, activeFile, text, original);
    showFile(activeFile, text, false);
    if (deviceMode.value === type && cardList.length) {
      selectedItemIndex = Math.min(index, cardList.length - 1);
      selectPreviewCard();
    }
    if (bookLibrary.directory) notifySave(`${target} deleted.`);
    else downloadFile(text);
  });
}

function updateSaveButton() {
  const save = byId('save');
  byId('save-label').textContent = save.closest('#item-toolbar')
    ? (bookLibrary.directory ? 'Save' : 'Download')
    : saveLabel(indexDraft ? 'Index' : 'File');
  byId('save-icon').setAttribute('href', `/images/lucide/icons.svg#${bookLibrary.directory ? 'save' : 'download'}`);
  save.disabled = Boolean(indexError) || Boolean(bookLibrary.directory && !(hasItemDraft() || dirty() || original === null));
}

function saveLabel(target) {
  if (bookLibrary.directory) return target === 'Index' ? 'Save' : `Save ${target}`;
  return `Download ${target === 'Card' || target === 'Question' ? `${target} File` : target}`;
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
  const quizOnly = indexDraft.kind === 'quiz';
  byId('index-source-field').hidden = quizOnly;
  byId('index-flashcards-field').hidden = indexDraft.deck || quizOnly;
  byId('index-quiz-field').hidden = indexDraft.deck;
  indexForm.elements.namedItem('quiz').required = quizOnly;
  bookTitleInput.value = indexDraft.title;
  indexChapter.replaceChildren(...indexDraft.chapters.map(({ title, id }) => option(title, id)));
  return selectIndexChapter(selectedId);
}

function refreshIndexPreview() {
  syncSourceHighlight();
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

async function convertBookImage(file) {
  let bitmap;
  try {
    bitmap = await createImageBitmap(file);
  } catch {
    throw new Error(`Cannot open ${file.name} as an image.`);
  }
  const canvas = document.createElement('canvas');
  try {
    const scale = Math.min(1, 528 / bitmap.width, 792 / bitmap.height);
    canvas.width = Math.max(1, Math.round(bitmap.width * scale));
    canvas.height = Math.max(1, Math.round(bitmap.height * scale));
    const context = canvas.getContext('2d', { alpha: false });
    context.fillStyle = '#fff';
    context.fillRect(0, 0, canvas.width, canvas.height);
    context.drawImage(bitmap, 0, 0, canvas.width, canvas.height);
  } finally {
    bitmap.close();
  }
  const jpeg = await new Promise((resolve) => canvas.toBlob(resolve, 'image/jpeg', 0.9));
  if (jpeg?.type !== 'image/jpeg') throw new Error(`Cannot convert ${file.name} to JPEG.`);
  return jpeg;
}

async function saveItem() {
  if (!hasItemDraft()) return;
  const target = itemEdit.type === 'quiz' ? 'Question' : 'Card';
  const { isNew, item, type } = itemEdit;
  const errors = itemFieldErrors();
  if (errors.size) {
    itemEdit.validate = true;
    const [[field, message]] = errors;
    showingBack = type === 'quiz' ? field.startsWith('explanation')
      : field.startsWith('back') || field === 'ipa' || field === 'pos';
    renderCard();
    throw new Error(message);
  }
  const text = isNew ? appendStudyItem(original ?? '', editedItemText(item.block[0], 0), type, item.id)
    : editedItemText(original, cardList.indexOf(item));
  await bookLibrary.save(book, activeFile, text, original);
  showFile(activeFile, text, false);
  if (bookLibrary.directory) notifySave(`${target} saved.`);
  else downloadFile(text);
}

function editedItemText(text, index) {
  const replace = itemEdit.type === 'quiz' ? replaceQuiz : replaceCard;
  return replace(text, index, itemEdit.fields);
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
const deviceIpaMode = byId('device-ipa-mode');
const savedIpaMode = readEditorPreference('device-ipa-mode');
if ([...deviceIpaMode.options].some(({ value }) => value === savedIpaMode)) deviceIpaMode.value = savedIpaMode;
deviceIpaMode.onchange = () => {
  writeEditorPreference('device-ipa-mode', deviceIpaMode.value);
  renderCard();
};
if (readEditorPreference('device-reading-sync') === 'scroll') readingSync.value = 'scroll';
readingSync.onchange = () => {
  writeEditorPreference('device-reading-sync', readingSync.value);
  if (readingSync.value === 'scroll') syncReadingScroll();
  else {
    sourceMeasure.remove();
    sourceMeasure.replaceChildren();
    measuredSource = undefined;
    syncReadingCursor();
  }
};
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
  const addedRoute = addedBooks.some(({ id: addedId }) => addedId === route?.library);
  if (route?.library === historyLibraryId || addedRoute) {
    if (addedRoute || data.books.includes(route.book)) {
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
  bookLibrary = undefined;
  addedBookId = undefined;
  bookIndex = undefined;
  chapterMenu = undefined;
  activeFile = undefined;
  original = null;
  itemEdit = undefined;
  indexDraft = undefined;
  indexError = undefined;
  source.value = '';
  byId('workspace').hidden = true;
  byId('workspace').before(byId('status'));
  updateBookButtons();
}

const folderInput = byId('library-files');
const reconnect = byId('reconnect-library');
const canWriteFolder = typeof window.showDirectoryPicker === 'function';
const addBookFolder = byId('add-book-folder');
addBookFolder.hidden = !canWriteFolder;
addBookFolder.onclick = () => run(async () => {
  if (!await canLeave()) return;
  let directory;
  try {
    directory = await window.showDirectoryPicker({ id: 'crossstudy-book-folder', ...libraryPermission });
  } catch (error) {
    if (error.name === 'AbortError') return;
    throw error;
  }
  const selectedBook = new Library({ directory, singleBook: true });
  const text = await selectedBook.read(`${directory.name}/index.md`);
  if (text === null) throw new Error('Choose a book folder with index.md directly inside it.');
  const { title, kind } = readIndex(text);
  const libraryFolder = await library?.directory?.getDirectoryHandle(directory.name).catch(() => undefined);
  if (await libraryFolder?.isSameEntry(directory).catch(() => false)) {
    await refresh();
    await openBook(directory.name);
    notifySave('This book is already in Library Books.');
    return;
  }
  for (const record of addedBooks) {
    if (await record.directory.isSameEntry(directory).catch(() => false)) {
      await openBook(directory.name, undefined, undefined, record);
      notifySave('This book is already in Added Books.');
      return;
    }
  }
  const record = { id: crypto.randomUUID(), directory, title, kind };
  await updateAddedBooks([...addedBooks, record]);
  await openBook(directory.name, undefined, undefined, record);
});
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
byId('change-library-folder').onclick = byId('browse').onclick = async () => {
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
const createBookDialog = byId('create-book-dialog');
const createBookError = byId('create-book-error');
const createBookForm = byId('create');
const createBookKind = createBookForm.elements.namedItem('kind');
let customBookId = false;
createBookForm.oninput = (event) => {
  createBookError.hidden = true;
  if (event.target.name === 'id') customBookId = true;
  if (event.target.name === 'title' && !customBookId) {
    createBookForm.elements.namedItem('id').value = suggestBookId(event.target.value);
  }
};
function updateCreateBookKindHint() {
  byId('create-book-kind-hint').textContent = createBookKind.selectedOptions[0].dataset.hint;
}
createBookKind.onchange = updateCreateBookKindHint;
byId('open-create-book').onclick = () => {
  createBookError.hidden = true;
  createBookDialog.showModal();
};
byId('cancel-create-book').onclick = () => createBookDialog.close();
createBookForm.onsubmit = (event) => {
  event.preventDefault();
  const form = event.currentTarget;
  return run(async () => {
    createBookError.hidden = true;
    if (!await canLeave()) return;
    const data = new FormData(form);
    const id = data.get('id');
    try {
      await library.create(id, data.get('title'), data.get('kind'));
    } catch (error) {
      createBookError.textContent = error.message;
      createBookError.hidden = false;
      return;
    }
    form.reset();
    customBookId = false;
    updateCreateBookKindHint();
    createBookDialog.close();
    await refresh();
    await openBook(id, 'index.md');
    if (library.directory) notifySave('Folder created.');
    else report(`Draft created. Download its index and chapter files into ${id}/.`);
  });
};
function selectStudyItem(next, fromBreadcrumb = false) {
  if (!cardList[next]) return false;
  const select = () => {
    if (next === selectedItemIndex) return;
    selectedItemIndex = next;
    selectPreviewCard();
  };
  const focus = () => {
    if (!fromBreadcrumb) return;
    if (source.hidden) focusDeviceViewport();
    else {
      const { block } = cardList[selectedItemIndex];
      source.focus({ preventScroll: true });
      source.setSelectionRange(block.index, block.index + block[0].length);
    }
  };
  if (next !== selectedItemIndex && hasItemDraft()) {
    run(async () => {
      if (await resolveEditorDraft()) select();
    }).then(focus);
  } else {
    select();
    focus();
  }
  return true;
}
byId('previous-item').onclick = () => movePreview(-1);
byId('next-item').onclick = () => movePreview(1);
byId('new-item').onclick = newStudyItem;
byId('delete-item').onclick = deleteStudyItem;
deviceMode.onchange = () => {
  const next = deviceMode.value;
  if (!hasItemDraft()) {
    updateCards(true, next);
    focusDeviceViewport();
    return;
  }
  deviceMode.value = itemEdit.type;
  run(async () => {
    if (await resolveEditorDraft()) updateCards(true, next);
  }).then(focusDeviceViewport);
};
byId('device-back').onclick = closePreview;
byId('device-flip').onclick = flipPreview;
byId('device-previous').onclick = () => movePreview(-1);
byId('device-next').onclick = () => movePreview(1);
byId('open-card-preview').onclick = () => {
  if (indexDraft) {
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
new ResizeObserver(syncSourceHighlightBounds).observe(source);
window.addEventListener('resize', fitDevice);
setZoom(zoom);
source.addEventListener('click', syncReadingCursor);
readingFormat.onclick = (event) => {
  const button = event.target.closest('[data-markdown-format]');
  if (!button || readingFormat.hidden) return;
  readingHeadingOptions.open = false;
  const edit = formatMarkdownSelection(source.value, source.selectionStart, source.selectionEnd, button.dataset.markdownFormat);
  source.setRangeText(edit.text, edit.start, edit.end, 'end');
  source.focus({ preventScroll: true });
  source.setSelectionRange(edit.selectionStart, edit.selectionEnd);
  source.oninput();
};
readingHeadingOptions.onkeydown = (event) => {
  if (event.key !== 'Escape' || !readingHeadingOptions.open) return;
  event.preventDefault();
  readingHeadingOptions.open = false;
  readingHeadingOptions.querySelector('summary').focus();
};
source.addEventListener('compositionstart', () => sourceEditor.setAttribute('data-composing', ''));
source.addEventListener('compositionend', () => {
  sourceEditor.removeAttribute('data-composing');
  syncSourceHighlight();
});
source.addEventListener('scroll', () => {
  syncSourceHighlightScroll();
  if (readingSync.value !== 'scroll' || readingSync.hidden || readingScrollFrame !== undefined) return;
  readingScrollFrame = requestAnimationFrame(() => {
    readingScrollFrame = undefined;
    syncReadingScroll();
  });
});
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
      syncSourceHighlight();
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
    report('Chapter updated in the draft. Save the index to keep it.');
  } catch (error) {
    byId('edit-chapter-error').textContent = error.message;
  }
};
cardForm.oninput = quizForm.oninput = (event) => {
  if (event.target.type === 'file') return;
  const { name, value } = event.target;
  itemEdit.fields[name] = name === 'pos'
    ? [...cardForm.querySelectorAll('input[name="pos"]:checked')].map((input) => input.value).join(', ')
    : value;
  renderCard();
};
const bookImagesDialog = byId('book-images-dialog');
const bookImageList = byId('book-image-list');
const uploadBookImages = byId('upload-book-images');
const bookImagesStatus = byId('book-images-status');
const deleteBookImageDialog = byId('delete-book-image');
let chooseBookImage;

function confirmBookImageDeletion(path) {
  byId('delete-book-image-message').textContent =
    `Delete ${path} from this book? Any chapters, cards, or quizzes that use it will lose the image.`;
  deleteBookImageDialog.returnValue = 'cancel';
  deleteBookImageDialog.onclose = async () => {
    if (deleteBookImageDialog.returnValue !== 'delete') return;
    uploadBookImages.disabled = byId('close-book-images').disabled = bookImageList.inert = true;
    try {
      await navigator.locks.request('crossstudy-book-image-upload', () => bookLibrary.deleteBookImage(book, path));
      await refreshBookImages();
      bookImagesStatus.textContent = 'Image deleted.';
    } catch (error) {
      bookImagesStatus.textContent = error.message;
    } finally {
      uploadBookImages.disabled = byId('close-book-images').disabled = bookImageList.inert = false;
    }
  };
  deleteBookImageDialog.showModal();
}

async function refreshBookImages() {
  const paths = await bookLibrary.bookImages(book);
  if (!bookImagesDialog.open) return;
  bookImageList.replaceChildren();
  for (const path of paths) {
    const tile = document.createElement(chooseBookImage ? 'button' : 'div');
    if (chooseBookImage) {
      tile.type = 'button';
      tile.onclick = () => {
        const select = chooseBookImage;
        bookImagesDialog.close();
        select(path);
      };
    }
    const filename = path.split('/').at(-1);
    tile.title = path;
    appendDeviceImage(tile, path, filename);
    tile.append(filename);
    const entry = document.createElement('div');
    entry.className = 'book-image-entry';
    entry.append(tile);
    if (bookLibrary.directory) {
      const remove = document.createElement('button');
      remove.type = 'button';
      remove.className = 'quiz-image-remove';
      remove.setAttribute('aria-label', `Delete ${filename}`);
      remove.title = 'Delete image';
      remove.innerHTML = '<svg class="button-icon" aria-hidden="true"><use href="/images/lucide/icons.svg#trash-2"/></svg>';
      remove.onclick = () => confirmBookImageDeletion(path);
      entry.append(remove);
    }
    bookImageList.append(entry);
  }
  bookImagesStatus.textContent = !bookLibrary.directory
    ? 'Open the library with folder write access to upload images.'
    : paths.length ? '' : 'No images in this book yet.';
}

function openBookImages(select) {
  chooseBookImage = select;
  uploadBookImages.disabled = !bookLibrary.directory;
  bookImagesStatus.textContent = 'Loading images…';
  bookImagesDialog.showModal();
  refreshBookImages().catch((error) => { bookImagesStatus.textContent = error.message; });
}

bookImagesDialog.onclose = () => {
  bookImageList.replaceChildren();
  chooseBookImage = undefined;
};
bookImagesDialog.oncancel = (event) => {
  if (byId('close-book-images').disabled) event.preventDefault();
};
uploadBookImages.onchange = async () => {
  const files = [...uploadBookImages.files];
  if (!files.length) return;
  uploadBookImages.value = '';
  uploadBookImages.disabled = byId('close-book-images').disabled = bookImageList.inert = true;
  const failures = [];
  try {
    for (const file of files) {
      bookImagesStatus.textContent = `Uploading ${file.name}…`;
      try {
        const jpeg = await convertBookImage(file);
        await navigator.locks.request('crossstudy-book-image-upload', () => bookLibrary.addBookImage(book, jpeg));
      } catch (error) {
        failures.push(`${file.name}: ${error.message}`);
      }
    }
  } finally {
    uploadBookImages.disabled = byId('close-book-images').disabled = bookImageList.inert = false;
    await refreshBookImages().catch((error) => failures.push(error.message));
    if (failures.length) bookImagesStatus.textContent = failures.join(' ');
  }
};
byId('insert-reading-image').onclick = () => {
  const position = source.selectionEnd;
  openBookImages((path) => {
    const filename = path.split('/').at(-1);
    source.setRangeText(`\n\n![${filename}](${path})\n\n`, position, position, 'end');
    source.oninput();
    source.focus();
  });
};
for (const button of document.querySelectorAll('[data-choose-image]')) {
  const field = button.dataset.chooseImage;
  button.onclick = () => openBookImages((path) => {
    if (itemEdit.type === 'card' && itemEdit.fields[field] !== path) {
      itemEdit.fields[field.replace(/Image$/, 'Alt')] = path.split('/').at(-1).replace(/\]/g, '');
    }
    itemEdit.fields[field] = path;
    renderCard();
  });
  byId(`${field}-remove`).onclick = () => {
    if (!itemEdit) return;
    itemEdit.fields[field] = '';
    if (itemEdit.type === 'card') itemEdit.fields[field.replace(/Image$/, 'Alt')] = '';
    renderCard();
  };
}
cardForm.onsubmit = quizForm.onsubmit = (event) => {
  event.preventDefault();
  byId('save').click();
};
byId('edit-front').onclick = byId('quiz-edit-front').onclick = () => {
  if (showingBack) flipPreview();
};
byId('edit-back').onclick = byId('quiz-edit-back').onclick = () => {
  if (!showingBack) flipPreview();
};
async function saveActiveFile() {
  if (indexDraft && indexError) throw new Error(indexError);
  if (hasItemDraft()) {
    await saveItem();
    return;
  }
  const text = currentText();
  await bookLibrary.save(book, activeFile, text, original);
  if (activeFile === 'index.md') {
    showIndex(readIndex(text));
    const added = addedBooks.find(({ id }) => id === addedBookId);
    if (!added) await refresh();
    else if (added.title !== bookIndex.title || added.kind !== bookIndex.kind) {
      await updateAddedBooks(addedBooks.map((record) => record === added
        ? { ...record, title: bookIndex.title, kind: bookIndex.kind } : record));
    }
  }
  showFile(activeFile, text, false);
  if (bookLibrary.directory) {
    if (activeFile === 'index.md') notifySave('Index saved.');
    else if (activeFileMode === 'reading') notifySave('Chapter saved.');
    else notifySave('File saved.');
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
    report('Chapter removed from the draft. Save the index to keep it.');
  } catch (error) {
    byId('edit-chapter-error').textContent = error.message;
  }
}
byId('remove-chapter').onclick = removeChapterFromDraft;
byId('cancel-editing-chapter').onclick = () => editChapterDialog.close();
byId('add-chapter').onclick = () => {
  if (indexError) return;
  const quizOnly = indexDraft.kind === 'quiz';
  byId('new-chapter-content-types').hidden = quizOnly;
  newChapterForm.elements.namedItem('reading').disabled = quizOnly;
  newChapterForm.elements.namedItem('flashcards').disabled = quizOnly;
  newChapterForm.elements.namedItem('quiz').checked = quizOnly;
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
  byId('new-chapter-path').textContent = id.value ? paths.filter(([field]) => {
    const input = newChapterForm.elements.namedItem(field);
    return input.checked && !input.disabled;
  })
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
    report('Chapter added to the draft. Save the index, then open and save the chapter files.');
  } catch (error) {
    byId('add-chapter-error').textContent = error.message;
  }
};
window.addEventListener('beforeunload', (event) => {
  if (dirty() || hasItemDraft() || hasChapterDialogDraft()) event.preventDefault();
});
window.addEventListener('popstate', (event) => {
  pendingHistoryEntry = event.state?.crossStudy;
  processBrowserHistory();
});
run(async () => {
  addedBooks = await recallAddedBooks().catch(() => undefined) ?? [];
  renderAddedBooks();
  showLibraryStatus(await refresh());
  if (!canWriteFolder) return;
  const stored = await recallDirectory().catch(() => undefined);
  if (!stored) {
    if (addedBooks.some(({ id }) => id === activeHistoryEntry.route?.library)) {
      await restoreScreen(activeHistoryEntry.route);
    }
    return;
  }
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
    if (addedBooks.some(({ id }) => id === activeHistoryEntry.route?.library)) {
      await restoreScreen(activeHistoryEntry.route);
    }
  }
});
