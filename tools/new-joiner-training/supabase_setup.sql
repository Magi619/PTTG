-- New Joiner Training Monitor: invite-only shared backend
-- Run this complete file in Supabase Dashboard -> SQL Editor as the project owner.
-- Then create five Auth users and run the membership mapping statements at the bottom.

create extension if not exists pgcrypto;

create table if not exists public.training_members (
  user_id uuid primary key references auth.users(id) on delete cascade,
  email text not null unique,
  display_name text not null,
  role text not null check (role in ('observer','trainer')),
  trainer_index smallint null check (trainer_index between 0 and 3),
  created_at timestamptz not null default now(),
  constraint training_member_role_index_check check (
    (role = 'observer' and trainer_index is null) or
    (role = 'trainer' and trainer_index between 0 and 3)
  )
);

create table if not exists public.training_workspace (
  id text primary key check (id = 'main'),
  joiner_name text not null default '',
  plan_days integer not null default 10 check (plan_days between 1 and 365),
  daily_hours numeric(4,2) not null default 8 check (daily_hours between 1 and 24),
  trainers jsonb not null default '["Trainer 1","Trainer 2","Trainer 3","Trainer 4"]'::jsonb,
  observer jsonb not null default '{}'::jsonb,
  updated_at timestamptz not null default now(),
  updated_by uuid null references auth.users(id)
);

create table if not exists public.training_jobs (
  job_name text primary key,
  trainer_index smallint not null default -1 check (trainer_index between -1 and 3),
  sop_ref text not null default '',
  checks jsonb not null default '[]'::jsonb,
  custom_tasks jsonb not null default '[]'::jsonb,
  updated_at timestamptz not null default now(),
  updated_by uuid null references auth.users(id)
);

create table if not exists public.training_logs (
  id uuid primary key default gen_random_uuid(),
  log_date date not null,
  job_name text not null,
  activity_type text not null check (activity_type in ('training','practice','productive','qa','idle')),
  trainer_index smallint null check (trainer_index between 0 and 3),
  trainer_name text not null default '',
  hours numeric(5,2) not null check (hours > 0 and hours <= 24),
  note text not null default '',
  created_by uuid not null references auth.users(id) default auth.uid(),
  created_at timestamptz not null default now()
);

create or replace function public.is_training_member()
returns boolean language sql stable security definer set search_path = public
as $$ select exists (select 1 from public.training_members m where m.user_id = auth.uid()); $$;

create or replace function public.is_training_observer()
returns boolean language sql stable security definer set search_path = public
as $$ select exists (select 1 from public.training_members m where m.user_id = auth.uid() and m.role = 'observer'); $$;

create or replace function public.current_training_trainer_index()
returns smallint language sql stable security definer set search_path = public
as $$ select m.trainer_index from public.training_members m where m.user_id = auth.uid() and m.role = 'trainer' limit 1; $$;

revoke all on function public.is_training_member() from public, anon;
revoke all on function public.is_training_observer() from public, anon;
revoke all on function public.current_training_trainer_index() from public, anon;
grant execute on function public.is_training_member() to authenticated;
grant execute on function public.is_training_observer() to authenticated;
grant execute on function public.current_training_trainer_index() to authenticated;

revoke all on public.training_members, public.training_workspace, public.training_jobs, public.training_logs from anon;
grant usage on schema public to authenticated;
grant select on public.training_members to authenticated;
grant select, update on public.training_workspace to authenticated;
grant select, update on public.training_jobs to authenticated;
grant select, insert, update, delete on public.training_logs to authenticated;

alter table public.training_members enable row level security;
alter table public.training_workspace enable row level security;
alter table public.training_jobs enable row level security;
alter table public.training_logs enable row level security;

drop policy if exists "members read own or observer" on public.training_members;
create policy "members read own or observer" on public.training_members
for select to authenticated
using (user_id = auth.uid() or public.is_training_observer());

drop policy if exists "workspace members read" on public.training_workspace;
create policy "workspace members read" on public.training_workspace
for select to authenticated using (public.is_training_member());

drop policy if exists "observer updates workspace" on public.training_workspace;
create policy "observer updates workspace" on public.training_workspace
for update to authenticated using (public.is_training_observer()) with check (public.is_training_observer());

drop policy if exists "view assigned jobs or observer sees all" on public.training_jobs;
create policy "view assigned jobs or observer sees all" on public.training_jobs
for select to authenticated
using (public.is_training_observer() or trainer_index = public.current_training_trainer_index());

drop policy if exists "edit assigned jobs or observer edits all" on public.training_jobs;
create policy "edit assigned jobs or observer edits all" on public.training_jobs
for update to authenticated
using (public.is_training_observer() or trainer_index = public.current_training_trainer_index())
with check (public.is_training_observer() or trainer_index = public.current_training_trainer_index());

drop policy if exists "view own logs or observer sees all" on public.training_logs;
create policy "view own logs or observer sees all" on public.training_logs
for select to authenticated
using (public.is_training_observer() or created_by = auth.uid());

drop policy if exists "add own trainer logs or observer adds logs" on public.training_logs;
create policy "add own trainer logs or observer adds logs" on public.training_logs
for insert to authenticated
with check (public.is_training_observer() or (created_by = auth.uid() and trainer_index = public.current_training_trainer_index()));

drop policy if exists "delete own logs or observer deletes logs" on public.training_logs;
create policy "delete own logs or observer deletes logs" on public.training_logs
for delete to authenticated
using (public.is_training_observer() or created_by = auth.uid());

drop policy if exists "update own logs or observer updates logs" on public.training_logs;
create policy "update own logs or observer updates logs" on public.training_logs
for update to authenticated
using (public.is_training_observer() or created_by = auth.uid())
with check (public.is_training_observer() or created_by = auth.uid());

insert into public.training_workspace (id) values ('main') on conflict (id) do nothing;

do $$
declare
  job text;
  check_list jsonb := jsonb_build_array(
    jsonb_build_object('id','b0','label','Latest SOP / reference document shared and version checked','done',false,'base',true),
    jsonb_build_object('id','b1','label','Purpose, scope and expected output explained','done',false,'base',true),
    jsonb_build_object('id','b2','label','End-to-end process walkthrough completed','done',false,'base',true),
    jsonb_build_object('id','b3','label','Trainer demonstrated the task using a real or sample case','done',false,'base',true),
    jsonb_build_object('id','b4','label','New joiner completed a hands-on practice task','done',false,'base',true),
    jsonb_build_object('id','b5','label','Quality checks and acceptance criteria explained','done',false,'base',true),
    jsonb_build_object('id','b6','label','Common errors, dependencies and escalation path covered','done',false,'base',true),
    jsonb_build_object('id','b7','label','New joiner completed a task with trainer review','done',false,'base',true),
    jsonb_build_object('id','b8','label','Trainer confirmed readiness / follow-up actions recorded','done',false,'base',true)
  );
begin
  foreach job in array array['D365','LANDING PAGE','CONTENTFUL','PROMOTION','CASE IMAGE','MP UPLOADS','CONTI MATRIX / Toga','PO & PA','GMS','QA','Adhoc','Overview'] loop
    insert into public.training_jobs (job_name, trainer_index, sop_ref, checks, custom_tasks)
    values (job, -1, '', check_list, '[]'::jsonb)
    on conflict (job_name) do nothing;
  end loop;
end $$;

-- Add one observer and four trainers AFTER creating their accounts in Authentication -> Users.
-- Replace each sample email with the exact email used to create that Supabase Auth user.
-- Run the five INSERT statements together; they will match the Auth user UUID automatically.
insert into public.training_members (user_id,email,display_name,role,trainer_index)
select id, email, 'Observer', 'observer', null from auth.users where lower(email)=lower('observer@example.com')
on conflict (user_id) do update set email=excluded.email, display_name=excluded.display_name, role=excluded.role, trainer_index=excluded.trainer_index;

insert into public.training_members (user_id,email,display_name,role,trainer_index)
select id, email, 'Trainer 1', 'trainer', 0 from auth.users where lower(email)=lower('trainer1@example.com')
on conflict (user_id) do update set email=excluded.email, display_name=excluded.display_name, role=excluded.role, trainer_index=excluded.trainer_index;

insert into public.training_members (user_id,email,display_name,role,trainer_index)
select id, email, 'Trainer 2', 'trainer', 1 from auth.users where lower(email)=lower('trainer2@example.com')
on conflict (user_id) do update set email=excluded.email, display_name=excluded.display_name, role=excluded.role, trainer_index=excluded.trainer_index;

insert into public.training_members (user_id,email,display_name,role,trainer_index)
select id, email, 'Trainer 3', 'trainer', 2 from auth.users where lower(email)=lower('trainer3@example.com')
on conflict (user_id) do update set email=excluded.email, display_name=excluded.display_name, role=excluded.role, trainer_index=excluded.trainer_index;

insert into public.training_members (user_id,email,display_name,role,trainer_index)
select id, email, 'Trainer 4', 'trainer', 3 from auth.users where lower(email)=lower('trainer4@example.com')
on conflict (user_id) do update set email=excluded.email, display_name=excluded.display_name, role=excluded.role, trainer_index=excluded.trainer_index;

-- Verify memberships:
-- select display_name, role, trainer_index, email from public.training_members order by role, trainer_index;

-- Enable Realtime for these three tables (skip any table already in the publication).
do $$
declare tbl text;
begin
  foreach tbl in array array['training_workspace','training_jobs','training_logs'] loop
    if not exists (
      select 1 from pg_publication_tables
      where pubname = 'supabase_realtime' and schemaname = 'public' and tablename = tbl
    ) then
      execute format('alter publication supabase_realtime add table public.%I', tbl);
    end if;
  end loop;
end $$;

alter table public.training_jobs replica identity full;
alter table public.training_logs replica identity full;
