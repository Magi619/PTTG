# PTTG online shared squads — Supabase setup

The randomizer currently runs on GitHub Pages. GitHub Pages is static hosting, so it cannot safely store a private GitHub write token or write a shared JSON file from every visitor's browser. This integration uses Supabase Postgres as the shared database.

## What this provides

- Everyone visiting PTTG reads the same shared squad list from the database.
- Changes are published to the shared row and become visible to everyone.
- Realtime notifications refresh other open randomizer pages when squads change.
- Only a signed-in account explicitly allowlisted as a PTTG squad admin can add, rename or delete squads and player names.
- The Supabase publishable key is used in the browser with Row Level Security. No secret/service-role key is used in the website.

## 1. Create a Supabase project

1. Open https://supabase.com/dashboard and create a project.
2. Choose a strong database password and keep it private.
3. Wait until the project is ready.

The Free plan is sufficient for a small PTTG hobby project, subject to Supabase's usage limits. Free projects may pause after one week of inactivity; opening the site does not necessarily keep a paused project active.

## 2. Create the shared database table

1. In the Supabase project, open **SQL Editor**.
2. Open this repository file: `tools/marvel-rivals/data/supabase-setup.sql`.
3. Copy the complete SQL and run it in the SQL Editor.

The script creates:
- `pttg_shared_squads` — the one public shared squad document.
- `pttg_squad_admins` — the allowlist of users who may edit.
- Row Level Security policies: public read, admin-only writes.
- A starter Squad 1 containing the current PTTG names.
- Realtime publication for live refreshes.

## 3. Create your admin login

1. In Supabase, open **Authentication → Users**.
2. Add a user using your own email address and a password.
3. Verify/confirm the user if your project requires it.
4. Copy that user's **UUID**.
5. In SQL Editor, run this statement, replacing the UUID:

```sql
insert into public.pttg_squad_admins (user_id)
values ('PASTE-YOUR-AUTH-USER-UUID-HERE')
on conflict (user_id) do nothing;
```

Do not send your password to ChatGPT. The site uses the email/password form inside **Manage players → Admin sign in**.

## 4. Add your browser-safe project details

1. In Supabase, open **Project Settings → API Keys**.
2. Copy the **Project URL**.
3. Copy the **Publishable key** (usually starts with `sb_publishable_`). Older projects may label it `anon`.
4. In this repository, edit `tools/marvel-rivals/randomizer/supabase-config.js`:

```js
window.PTTG_SUPABASE_CONFIG = {
  url: "https://YOUR-PROJECT-REF.supabase.co",
  publishableKey: "sb_publishable_YOUR_KEY"
};
```

5. Commit the config file to `main` (or send the Project URL and Publishable key so the PTTG repository config can be updated).

The Project URL and Publishable key are designed for browser use. **Never use or share the Supabase Secret key or service_role key in the website or chat.** The SQL policies are what protect writes.

## 5. Use the online squad manager

1. Open the PTTG randomizer and refresh the page.
2. Open **Manage players**.
3. The status should say **ONLINE · Shared squads are public**.
4. Click **Admin sign in** and sign in with the user you added to the admin allowlist.
5. Add/rename/delete squads or edit the six names.
6. Click **Save squad**. The changes are written to the shared online database.
7. Other visitors see the change immediately through realtime updates or when they next open/refresh the page.

## Existing browser-only squad edits

The current browser may already contain a local squad copy under the old version. Before switching over, open the current randomizer and use **Download squads.json** to keep a backup. After Supabase is connected, import that JSON while signed in as admin and click **Save squad** to publish it. The SQL starter seed only inserts the initial Squad 1 when the online row does not already exist.

## Security model

- Public: SELECT only.
- Authenticated but not allowlisted: SELECT only.
- Allowlisted PTTG admin: SELECT, INSERT and UPDATE.
- No public visitor can delete or overwrite squads.
