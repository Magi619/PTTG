(() => {
  "use strict";

  const root = document.documentElement;
  const themeStorageKey = "maksoft:theme";
  const themeColorMeta = document.querySelector('meta[name="theme-color"]');
  const themeToggle = document.getElementById("themeToggle");
  const themeToggleText = themeToggle?.querySelector(".theme-toggle-text");

  function readSavedTheme() {
    try {
      const value = window.localStorage.getItem(themeStorageKey);
      return value === "light" || value === "dark" ? value : null;
    } catch {
      return null;
    }
  }

  function getSystemTheme() {
    try {
      return window.matchMedia &&
        window.matchMedia("(prefers-color-scheme: dark)").matches
        ? "dark"
        : "light";
    } catch {
      return "light";
    }
  }

  function applyTheme(theme, persist = false) {
    const nextTheme = theme === "dark" ? "dark" : "light";

    root.dataset.theme = nextTheme;
    root.style.colorScheme = nextTheme;

    if (themeColorMeta) {
      themeColorMeta.content = nextTheme === "dark" ? "#0d1117" : "#f5f5f7";
    }

    if (themeToggle) {
      const isDark = nextTheme === "dark";
      const actionLabel = isDark ? "Switch to light mode" : "Switch to dark mode";

      themeToggle.setAttribute("aria-pressed", String(isDark));
      themeToggle.setAttribute("aria-label", actionLabel);
      themeToggle.title = actionLabel;

      if (themeToggleText) {
        themeToggleText.textContent = isDark ? "Light mode" : "Dark mode";
      }
    }

    if (persist) {
      try {
        window.localStorage.setItem(themeStorageKey, nextTheme);
      } catch {
        // The theme still applies for this page view if storage is blocked.
      }
    }
  }

  const savedTheme = readSavedTheme();
  applyTheme(savedTheme || getSystemTheme());

  themeToggle?.addEventListener("click", () => {
    const nextTheme = root.dataset.theme === "dark" ? "light" : "dark";
    applyTheme(nextTheme, true);
  });

  // Keep the dashboard in step when a tool changes the shared Maksoft theme.
  window.addEventListener("storage", event => {
    if (event.key === themeStorageKey) {
      applyTheme(readSavedTheme() || getSystemTheme());
    }
  });

  // Follow OS appearance changes only until the visitor chooses a theme.
  try {
    const systemThemeQuery = window.matchMedia("(prefers-color-scheme: dark)");
    const onSystemThemeChange = event => {
      if (!readSavedTheme()) applyTheme(event.matches ? "dark" : "light");
    };

    if (systemThemeQuery.addEventListener) {
      systemThemeQuery.addEventListener("change", onSystemThemeChange);
    } else if (systemThemeQuery.addListener) {
      systemThemeQuery.addListener(onSystemThemeChange);
    }
  } catch {
    // Older or restricted browsers can still use the manual toggle.
  }

  const grid = document.getElementById("toolGrid");
  if (!grid) return;

  const keyFav = "maksoft:favorites";
  const keyRecent = "maksoft:recent";

  function readArray(key, fallback) {
    try {
      const value = JSON.parse(window.localStorage.getItem(key));
      return Array.isArray(value) ? value : fallback;
    } catch {
      return fallback;
    }
  }

  function writeArray(key, value) {
    try {
      window.localStorage.setItem(key, JSON.stringify(value));
    } catch {
      // Favourites and recent tools remain usable for this page view.
    }
  }

  const favorites = new Set(readArray(keyFav, []));
  let recent = readArray(keyRecent, []);

  const search = document.getElementById("toolSearch");
  const filters = [...document.querySelectorAll(".filter-chip")];
  const count = document.getElementById("visibleCount");
  const empty = document.getElementById("noResults");
  const recentWrap = document.getElementById("recentTools");
  const recentList = document.getElementById("recentList");

  let category = "all";
  const originalCards = [...grid.querySelectorAll(".tool-card")];

  const cards = originalCards.map(original => {
    const article = document.createElement("article");

    article.className = original.className;
    article.dataset.name = original.dataset.name || "";
    article.dataset.category = original.dataset.category || "";
    article.dataset.description = original.dataset.description || "";
    article.dataset.href = original.getAttribute("href") || "";

    const link = document.createElement("a");
    link.className = "tool-card-link";
    link.href = article.dataset.href;

    const target = original.getAttribute("target");
    if (target) link.target = target;

    const rel = original.getAttribute("rel");
    if (rel) link.rel = rel;

    link.setAttribute("aria-label", "Open " + article.dataset.name);

    while (original.firstChild) {
      link.appendChild(original.firstChild);
    }

    article.appendChild(link);

    if (!article.classList.contains("tool-card-upcoming")) {
      const favoriteButton = document.createElement("button");
      favoriteButton.type = "button";
      favoriteButton.className = "favorite-toggle";
      favoriteButton.textContent = "☆";
      favoriteButton.setAttribute("aria-label", "Add " + article.dataset.name + " to favourites");
      favoriteButton.setAttribute("aria-pressed", "false");

      favoriteButton.addEventListener("click", event => {
        event.preventDefault();
        event.stopPropagation();

        const name = article.dataset.name;
        if (favorites.has(name)) {
          favorites.delete(name);
        } else {
          favorites.add(name);
        }

        writeArray(keyFav, [...favorites]);
        paintFavorites();
        runFilter();
      });

      article.appendChild(favoriteButton);

      link.addEventListener("click", () => {
        recent = [{
          name: article.dataset.name,
          href: article.dataset.href,
          category: article.dataset.category
        }, ...recent.filter(item => item.name !== article.dataset.name)].slice(0, 4);

        writeArray(keyRecent, recent);
      });
    }

    original.replaceWith(article);
    return article;
  });

  function paintFavorites() {
    cards.forEach(card => {
      const button = card.querySelector(".favorite-toggle");
      if (!button) return;

      const active = favorites.has(card.dataset.name);
      button.textContent = active ? "★" : "☆";
      button.classList.toggle("is-favorite", active);
      button.setAttribute("aria-pressed", String(active));
      button.setAttribute(
        "aria-label",
        (active ? "Remove " : "Add ") + card.dataset.name +
        (active ? " from" : " to") + " favourites"
      );
    });
  }

  function paintRecent() {
    if (!recentList || !recentWrap) return;

    recentList.replaceChildren();

    const validRecent = recent.filter(item =>
      cards.some(card => card.dataset.name === item.name)
    );
    recent = validRecent.slice(0, 4);

    if (!recent.length) {
      recentWrap.hidden = true;
      return;
    }

    recentWrap.hidden = false;

    recent.forEach(item => {
      const link = document.createElement("a");
      link.className = "recent-pill";
      link.href = item.href;

      const label = document.createElement("span");
      label.textContent = item.name;

      const arrow = document.createElement("b");
      arrow.textContent = "↗";

      link.append(label, arrow);

      link.addEventListener("click", () => {
        recent = [item, ...recent.filter(entry => entry.name !== item.name)].slice(0, 4);
        writeArray(keyRecent, recent);
      });

      recentList.appendChild(link);
    });
  }

  function runFilter() {
    const query = (search?.value || "").toLowerCase().trim();
    let visibleCount = 0;

    cards.forEach(card => {
      const isFavorite = favorites.has(card.dataset.name);
      const matchesCategory = category === "all" ||
        (category === "Favorites" ? isFavorite : card.dataset.category === category);

      const searchableText = [
        card.dataset.name,
        card.dataset.description,
        card.dataset.category
      ].join(" ").toLowerCase();

      const visible = matchesCategory && searchableText.includes(query);
      card.hidden = !visible;

      if (visible) visibleCount++;
    });

    if (count) count.textContent = String(visibleCount);
    if (empty) empty.hidden = visibleCount !== 0;
  }

  filters.forEach(button => {
    button.addEventListener("click", () => {
      filters.forEach(filter => filter.classList.toggle("active", filter === button));
      category = button.dataset.filter || "all";
      runFilter();
    });
  });

  search?.addEventListener("input", runFilter);

  const year = document.getElementById("year");
  if (year) year.textContent = String(new Date().getFullYear());

  const menu = document.getElementById("menuToggle");
  const mainNav = document.querySelector(".main-nav");

  menu?.addEventListener("click", () => {
    const isOpen = mainNav?.classList.toggle("open") || false;
    menu.setAttribute("aria-expanded", String(isOpen));
    menu.setAttribute("aria-label", isOpen ? "Close menu" : "Open menu");
    menu.textContent = isOpen ? "×" : "☰";
  });

  document.querySelectorAll(".main-nav a").forEach(link => {
    link.addEventListener("click", () => {
      mainNav?.classList.remove("open");
      menu?.setAttribute("aria-expanded", "false");
      if (menu) {
        menu.setAttribute("aria-label", "Open menu");
        menu.textContent = "☰";
      }
    });
  });

  document.addEventListener("keydown", event => {
    if ((event.metaKey || event.ctrlKey) && event.key.toLowerCase() === "k") {
      event.preventDefault();
      search?.focus();
    }

    if (event.key === "Escape") search?.blur();
  });

  paintFavorites();
  paintRecent();
  runFilter();
})();
