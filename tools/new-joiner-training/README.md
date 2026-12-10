# New Joiner Training Monitor — GitHub Pages + Supabase Realtime

This is a shared, invite-only training tracker. GitHub Pages hosts the interface; Supabase provides sign-in, database storage, row-level permissions and live synchronization.

## Files

- `index.html` — tracker interface
- `config.js` — public Supabase Project URL and Publishable key
- `supabase_setup.sql` — tables, seed data, role-based access rules, Realtime and five membership templates

## 1. Create the Supabase project

1. Open [Supabase](https://supabase.com/dashboard) and create a project.
2. In **Project Settings → API Keys**, copy the **Project URL** and the **Publishable key** (`sb_publishable_...`). A legacy `anon` public key also works.
3. Open `config.js` and replace `YOUR_SUPABASE_PROJECT_URL` and `YOUR_SUPABASE_PUBLISHABLE_KEY` with those two values.
4. Do **not** use a secret key or `service_role` key in `config.js`. The browser file is public; database access is protected by the SQL Row Level Security policies.

## 2. Create the database

1. In Supabase, open **SQL Editor → New query**.
2. Open `supabase_setup.sql`, copy the complete contents and run it.
3. The script creates the workspace, 12 job rows, time-log table, role policies and Realtime publication entries. The sample membership statements are at the bottom.

## 3. Create the five user accounts

1. In Supabase, open **Authentication → Users → Add user**.
2. Create one account for the observer and one for each of the four trainers. Use the exact work email addresses they will use to sign in, and set temporary passwords.
3. In `supabase_setup.sql`, replace `observer@example.com`, `trainer1@example.com`, `trainer2@example.com`, `trainer3@example.com`, and `trainer4@example.com` with the exact five addresses. Update the display names in those statements if desired.
4. Run the five membership `INSERT` statements at the bottom of the SQL file. (You can run the whole file again; the schema and seed inserts are idempotent.)
5. Confirm five rows appear in `public.training_members` using the verification query at the end of the SQL file.
6. For an invite-only workspace, disable public sign-ups in **Authentication → Providers / Sign-in settings** after creating the accounts. Only users you add in the dashboard and register in `training_members` can enter the tracker.

## 4. Publish through GitHub Pages

The app is stored in `tools/new-joiner-training/` in the `Magi619/PTTG` repository. If GitHub Pages is publishing from the `main` branch and repository root (as the rest of this project does), the app URL is:

`https://magi619.github.io/PTTG/tools/new-joiner-training/`

The `config.js` change is needed before the sign-in screen can connect. After the commit reaches `main`, allow GitHub Pages to finish publishing, then open the URL above.

## 5. How the permissions work

- **Observer:** edits joiner details, trainer names, topic assignments, all SOP checklists, all time logs, and sees all progress/utilization.
- **Trainer 1–4:** can see and update only jobs assigned to their own trainer index, and can add/delete their own time-log entries. They cannot change the trainer roster or job assignments.
- **All five members:** sign in with email/password. There is no public sign-up form.
- **Live sync:** changes to job checklists, setup and time logs are pushed through Supabase Realtime to signed-in clients.

Assign work from the observer account. Trainer indexes are fixed as Trainer 1 = 0, Trainer 2 = 1, Trainer 3 = 2 and Trainer 4 = 3 in the database.

## Important security note

GitHub Pages is a public static host and the HTML/config files are publicly viewable. This is expected: a Supabase Publishable/anon key is not a secret. The SQL enables Row Level Security and grants access only to matching authenticated members. Never place a Supabase secret/service-role key in this repository. Avoid putting confidential employee data in this tracker unless your company approves Supabase as a storage provider.