#!/usr/bin/env python3
"""Build a reviewable Marvel Rivals roster from public rivals.gs hero pages.

The updater deliberately fails closed: if the source layout changes, a hero
role cannot be read explicitly, or a portrait URL is missing, it will not
write a partial roster. Unreleased characters are not read from their section.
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
INDEX_URL = BASE + "/"
ROLE_NAMES = ("Vanguard", "Duelist", "Strategist")
ROLE_RE = re.compile(r"\b(Vanguard|Duelist|Strategist)\b", re.I)
ROLE_LABEL_RE = re.compile(r"\bRole\s*:?\s*(Vanguard|Duelist|Strategist)\b", re.I)
MIN_HEROES = 50
USER_AGENT = "PTTG-Marvel-Rivals-Roster-Updater/1.0 (fan project; source attribution retained)"


def fetch(session: requests.Session, url: str) -> str:
    response = session.get(url, timeout=(10, 30))
    response.raise_for_status()
    response.encoding = response.encoding or "utf-8"
    return response.text


def clean_name(value: str) -> str:
    value = re.sub(r"\s+", " ", value or "").strip()
    value = re.sub(r"\s*[|–—-]\s*Marvel Rivals.*$", "", value, flags=re.I)
    return value


def hero_links(soup: BeautifulSoup) -> list[tuple[str, str]]:
    """Collect only /heroes/<slug>/ links, excluding unreleased section links."""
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
        label = clean_name(anchor.get("aria-label", "") or anchor.get("title", "") or anchor.get_text(" ", strip=True))
        # Some image-only cards have no visible text; the profile page H1 is the fallback.
        rows[slug] = (slug, label)
    return sorted(rows.values(), key=lambda row: row[0].casefold())


def extract_role(soup: BeautifulSoup, hero_name: str, page_url: str) -> list[str]:
    # rivals.gs hero pages expose the field as "Details / Role / <role>".
    # Search for the explicit field label, not generic mentions in ability text.
    page_text = re.sub(r"\s+", " ", soup.get_text(" ", strip=True))
    matches = []
    for match in ROLE_LABEL_RE.finditer(page_text):
        role = next(r for r in ROLE_NAMES if r.lower() == match.group(1).lower())
        if role not in matches:
            matches.append(role)

    if len(matches) == 1:
        return matches
    if len(matches) > 1:
        raise ValueError(f"Multiple role labels found for {hero_name!r}: {matches!r} at {page_url}")

    # Structured data and accessible role badges are valid fallbacks.
    structured = []
    for tag in soup.find_all(True):
        attrs = tag.attrs or {}
        data_role = str(attrs.get("data-role", ""))
        aria = str(attrs.get("aria-label", ""))
        classes = attrs.get("class", [])
        class_text = " ".join(classes) if isinstance(classes, list) else str(classes)
        if "role" not in class_text.lower() and not data_role and not ROLE_RE.search(aria):
            continue
        candidate = data_role or aria
        found = ROLE_RE.findall(candidate)
        if len(found) == 1:
            role = next(r for r in ROLE_NAMES if r.lower() == found[0].lower())
            if role not in structured:
                structured.append(role)
    if len(structured) == 1:
        return structured
    raise ValueError(f"Could not read one explicit role for {hero_name!r} at {page_url}")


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


def extract_hero(session: requests.Session, slug: str, label: str) -> dict:
    page_url = f"{BASE}/heroes/{slug}/"
    soup = BeautifulSoup(fetch(session, page_url), "html.parser")
    name = clean_name(soup.find("h1").get_text(" ", strip=True) if soup.find("h1") else label)
    if len(name) < 2 or len(name) > 60:
        raise ValueError(f"Invalid name on {page_url}: {name!r}")

    roles = extract_role(soup, name, page_url)
    image = extract_image(soup, page_url)
    if not image:
        raise ValueError(f"No portrait image URL found for {name!r} at {page_url}")

    return {"id": slug, "name": name, "roles": roles, "image": image, "source": page_url}


def build_roster() -> tuple[list[dict], dict]:
    session = requests.Session()
    session.headers.update({"User-Agent": USER_AGENT})
    index_soup = BeautifulSoup(fetch(session, INDEX_URL), "html.parser")
    links = hero_links(index_soup)

    if len(links) < MIN_HEROES:
        raise RuntimeError(
            f"Found {len(links)} hero links on {INDEX_URL}; expected at least {MIN_HEROES}. "
            "Source layout may have changed or the roster may be incomplete. Refusing to publish."
        )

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

    # Only write after the full roster has passed all validation checks.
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
