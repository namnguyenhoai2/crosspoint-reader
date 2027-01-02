async function accessDirectory(mode, operation) {
  const database = await new Promise((resolve, reject) => {
    const request = indexedDB.open('crosspoint-study-editor', 1);
    request.onupgradeneeded = () => request.result.createObjectStore('preferences');
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });

  try {
    return await new Promise((resolve, reject) => {
      const transaction = database.transaction('preferences', mode);
      const request = operation(transaction.objectStore('preferences'));
      transaction.oncomplete = () => resolve(request.result);
      transaction.onabort = () => reject(transaction.error ?? request.error);
    });
  } finally {
    database.close();
  }
}

export function recallDirectory() {
  return accessDirectory('readonly', (store) => store.get('library-directory'));
}

export function rememberDirectory(record) {
  return accessDirectory('readwrite', (store) => store.put(record, 'library-directory'));
}

export function recallAddedBooks() {
  return accessDirectory('readonly', (store) => store.get('added-books'));
}

export function rememberAddedBooks(records) {
  return accessDirectory('readwrite', (store) => store.put(records, 'added-books'));
}

export function readEditorPreference(key) {
  try {
    return JSON.parse(localStorage.getItem(`crosspoint-study-editor:${key}`));
  } catch {
    return null;
  }
}

export function writeEditorPreference(key, value) {
  try {
    localStorage.setItem(`crosspoint-study-editor:${key}`, JSON.stringify(value));
  } catch {
    // Editing remains available when browser storage is blocked or full.
  }
}
