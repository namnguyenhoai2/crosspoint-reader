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

export function rememberDirectory(directory) {
  return accessDirectory('readwrite', (store) => store.put(directory, 'library-directory'));
}
