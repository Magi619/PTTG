-- PTTG Marvel Rivals shared squads
-- Run this entire file in Supabase Dashboard -> SQL Editor.
-- Public visitors can READ the shared squad list.
-- Only users explicitly listed in pttg_squad_admins can INSERT/UPDATE it.

create table if not exists public.pttg_shared_squads (
  id text primary key check (id = 'main'),
  squads jsonb not null,
  updated_at timestamptz not null default now(),
  updated_by uuid references auth.users(id) on delete set null
);

create table if not exists public.pttg_squad_admins (
  user_id uuid primary key references auth.users(id) on delete cascade,
  created_at timestamptz not null default now()
);

alter table public.pttg_shared_squads enable row level security;
alter table public.pttg_squad_admins enable row level security;

revoke all on table public.pttg_shared_squads from anon, authenticated;
revoke all on table public.pttg_squad_admins from anon, authenticated;
grant usage on schema public to anon, authenticated;
grant select on table public.pttg_shared_squads to anon, authenticated;
grant insert, update on table public.pttg_shared_squads to authenticated;
grant select on table public.pttg_squad_admins to authenticated;

drop policy if exists "Public can read PTTG shared squads" on public.pttg_shared_squads;
create policy "Public can read PTTG shared squads"
on public.pttg_shared_squads
for select
to anon, authenticated
using (true);

drop policy if exists "PTTG admins can create shared squads" on public.pttg_shared_squads;
create policy "PTTG admins can create shared squads"
on public.pttg_shared_squads
for insert
to authenticated
with check (
  exists (
    select 1
    from public.pttg_squad_admins a
    where a.user_id = (select auth.uid())
  )
);

drop policy if exists "PTTG admins can update shared squads" on public.pttg_shared_squads;
create policy "PTTG admins can update shared squads"
on public.pttg_shared_squads
for update
to authenticated
using (
  exists (
    select 1
    from public.pttg_squad_admins a
    where a.user_id = (select auth.uid())
  )
)
with check (
  exists (
    select 1
    from public.pttg_squad_admins a
    where a.user_id = (select auth.uid())
  )
);

drop policy if exists "Admins can read their own PTTG membership" on public.pttg_squad_admins;
create policy "Admins can read their own PTTG membership"
on public.pttg_squad_admins
for select
to authenticated
using (user_id = (select auth.uid()));

-- Seed the shared row from the current PTTG starter squad.
insert into public.pttg_shared_squads (id, squads)
values (
  'main',
  '[{"id":"squad-1","name":"Squad 1","players":["magi","startvoid","agasi","sathi","thor","ss"]}]'::jsonb
)
on conflict (id) do nothing;

-- Enable live updates for visitors who already have the randomizer open.
do $$
begin
  if not exists (
    select 1
    from pg_publication_tables
    where pubname = 'supabase_realtime'
      and schemaname = 'public'
      and tablename = 'pttg_shared_squads'
  ) then
    alter publication supabase_realtime add table public.pttg_shared_squads;
  end if;
end
$$;

-- After creating your admin user under Authentication -> Users,
-- add that user's UUID to the allowlist:
--
-- insert into public.pttg_squad_admins (user_id)
-- select id from auth.users where email = 'YOUR_ADMIN_EMAIL'
-- on conflict (user_id) do nothing;
