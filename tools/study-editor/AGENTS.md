# Study Editor verification

For routine changes, run the smallest relevant source checks. Run automated tests, including `node --test`, only when the user explicitly asks for them. Use the running `npm run dev` server to check browser behavior when available.

Run the Vite production build only when the user asks for it or when the change requires verifying production output, such as deployment configuration or asset paths.
