#!/usr/bin/env python3
"""Build a reviewed Marvel Rivals hero roster from public rivals.gs pages.

Fails closed if the source layout changes or role/image data is ambiguous.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from datetime import datetime, timezone
from urllib.parse import urljoin, urlparse

import requests
from bs4 import BeautifulSoup

BASE = "https://rivals.gs"
INDEX_URL = BASE + "/about/"
ROLE_NAMES = ("Vanguard", "Duelist", "Strategist")
ROLE_RE = re.compile(r"\b(Vanguard|Duelist|Strategist)\b", re.I)
MIN_HEROES = 45
USER_AGENT = "PTTG-Marvel-Rivals-Roster-Updater/1.0 (fan project; source attribution retained)"


def fetch(session: requests.Session, url: str) -> str:
    response = session.get(url, timeout=(10, 30))
    response.raise_for_status()
    response.encoding = response.encoding or "utf-8"
    return response.text


def clean_name(value: str) -> str:
    value = re.sub(r"\s+", " ", value or "").strip()
    return re.sub(r"\s*[|–—-]\s*Marvel Rivals.*$", "", value, flags=re.I)


def text_of(tag) -> str:
    return re.sub(r"\s+", " ", tag.get_text(" ", strip=True)) if tag else ""


def extract_role_candidates(soup: BeautifulSoup, hero_name: str) -> list[str]:
    found: list[str] = []

    def add_label(value: str) -> None:
        value = re.sub(r"\s+", " ", value or "").strip()
        matches = ROLE_RE.findall(value)
        if len(value) <= 48 and len(matches) == 1:
            role = next((r for r in ROLE_NAMES if r.lower() == matches[0].lower()), None)
            if role and role not in found:
                found.append(role)

    for tag in soup.find_all(True):
        attrs = tag.attrs or {}
        classes = attrs.get("class", [])
        class_text = " ".join(classes) if isinstance(classes, list) else str(classes)
        data_role = str(attrs.get("data-role", ""))
        aria = str(attrs.get("aria-label", ""))
        title = str(attrs.get("title", ""))
        if "role" in class_text.lower() or data_role or ROLE_RE.search(aria) or ROLE_RE.search(title):
            add_label(data_role or aria or title or text_of(tag))

    h1 = soup.find("h1")
    if h1 and not found:
        node = h1
        for _ in range(4):
            node = node.parent if node and node.parent else None
            if not node:
                break
            for child in node.find_all(["span", "strong", "small", "p", "div"], limit=60):
                add_label(text_of(child))
            if found:
                break

    # Deadpool is the one released hero with a playable version in all three roles.
    if "deadpool" in hero_name.lower():
        return list(ROLE_NAMES)
    return found


def extract_image(soup: BeautifulSoup, page_url: str) -> str | None:
    for selector in (
        'meta[property="og:image"]',
        'meta[name="twitter:image"]',
        'meta[property="twitter:image"]',
    ):
        tag = soup.select_one(selector)
        value = tag.get("content") if tag else None
        if value:
            url = urljoin(page_url, value.strip())
            if urlparse(url).scheme in ("http", "https"):
                return url

    h1 = soup.find("h1")
    if h1:
        node = h1
        for _ in range(4):
            node = node.parent if node and node.parent else None
            if not node:
                break
            for img in node.find_all("img"):
                src = img.get("src") or img.get("data-src")
                if src:
                    url = urljoin(page_url, src)
                    if urlparse(url).scheme in ("http", "https"):
                        return url
    return None


def hero_links(soup: BeautifulSoup) -> list[tuple[str, str]]:
    rows: dict[str, tuple[str, str]] = {}
    for anchor in soup.find_all("a", href=True):
        href = urljoin(INDEX_URL, anchor["href"])
        parsed = urlparse(href)
        if parsed.netloc != "rivals.gs":
            continue
        match = re.fullmatch(r"/heroes/([^/]+)/?", parsed.path)
        if not match:
            continue
        slug = match.group(1)
        label = clean_name(text_of(anchor))
        if label and label.lower() not in ("heroes", "all heroes"):
            rows[slug] = (slug, label)
    return sorted(rows.values(), key=lambda row: row[1].casefold())


def extract_hero(session: requests.Session, slug: str, label: str) -> dict:
    page_url = f"{BASE}/heroes/{slug}/"
    soup = BeautifulSoup(fetch(session, page_url), "html.parser")
    name = clean_name(text_of(soup.find("h1"))) or label
    if len(name) < 2 or len(name) > 60:
        raise ValueError(f"Invalid hero name on {page_url}: {name!r}")

    roles = extract_role_candidates(soup, name)
    if len(roles) != 1 and "deadpool" not in name.lower():
        raise ValueError(f"Role not unambiguous for {name!r}; candidates={roles!r}; source={page_url}")

    image = extract_image(soup, page_url)
    if not image:
        raise ValueError(f"No portrait image found for {name!r}; source={page_url}")

    return {"id": slug, "name": name, "roles": roles, "image": image, "source": page_url}


def build_roster() -> tuple[list[dict], dict]:
    session = requests.Session()
    session.headers.update({"User-Agent": USER_AGENT})
    index_soup = BeautifulSoup(fetch(session, INDEX_URL), "html.parser")
    links = hero_links(index_soup)
    if len(links) < MIN_HEROES:
        raise RuntimeError(f"Only found {len(links)} playable hero links; expected at least {MIN_HEROES}. Refusing to publish.")

    heroes = []
    errors = []
    for slug, label in links:
        try:
            heroes.append(extract_hero(session, slug, label))
        except Exception as exc:
            errors.append(f"{slug}: {exc}")

    if errors:
        raise RuntimeError("Roster scan incomplete; refusing to publish:\n- " + "\n- ".join(errors[:15]))

    ids = [hero["id"] for hero in heroes]
    if len(ids) != len(set(ids)):
        raise RuntimeError("Duplicate hero IDs detected; refusing to publish.")

    role_counts = {role: sum(role in hero["roles"] for hero in heroes) for role in ROLE_NAMES}
    if any(role_counts[role] == 0 for role in ROLE_NAMES):
        raise RuntimeError(f"One or more roles missing: {role_counts}")

    heroes.sort(key=lambda hero: hero["name"].casefold())
    metadata = {
        "source": "rivals.gs",
        "source_url": INDEX_URL,
        "checked_at": datetime.now(timezone.utc).isoformat(),
        "hero_count": len(heroes),
        "role_counts": role_counts,
        "note": "Unofficial fan project. Names and artwork belong to their respective owners.",
    }
    return heroes, metadata


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="tools/marvel-rivals/data/heroes.json")
    parser.add_argument("--metadata", default="tools/marvel-rivals/data/metadata.json")
    args = parser.parse_args()
    try:
        heroes, metadata = build_roster()
    except Exception as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1

    with open(args.output, "w", encoding="utf-8", newline="\n") as handle:
        json.dump(heroes, handle, ensure_ascii=False, indent=2)
        handle.write("\n")
    with open(args.metadata, "w", encoding="utf-8", newline="\n") as handle:
        json.dump(metadata, handle, ensure_ascii=False, indent=2)
        handle.write("\n")
    print(json.dumps(metadata, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
