(() => {
  "use strict";

  const KEY = "maksoft:theme";
  const root = document.documentElement;

  // Shared Maksoft favicon: absolute URL works from every nested GitHub Pages tool path.
  let icon = document.querySelector('link[rel~="icon"]');
  if (!icon) {
    icon = document.createElement("link");
    icon.rel = "icon";
    document.head.appendChild(icon);
  }
  icon.type = "image/svg+xml";
  icon.href = "https://magi619.github.io/PTTG/assets/maksoft-favicon.svg?v=1";



  // Load the shared seasonal layer on every tool page that uses the Maksoft theme.
  (() => {
    const source = document.currentScript && document.currentScript.src;
    if (!source) return;
    const cssUrl = new URL("maksoft-seasonal.css?v=1", source).href;
    if (!document.querySelector('link[data-maksoft-seasonal-style]')) {
      const link = document.createElement("link");
      link.rel = "stylesheet";
      link.href = cssUrl;
      link.dataset.maksoftSeasonalStyle = "true";
      document.head.appendChild(link);
    }
    const jsUrl = new URL("maksoft-seasonal.js?v=1", source).href;
    if (!document.querySelector('script[data-maksoft-seasonal-script]')) {
      const seasonalScript = document.createElement("script");
      seasonalScript.src = jsUrl;
      seasonalScript.async = false;
      seasonalScript.dataset.maksoftSeasonalScript = "true";
      document.head.appendChild(seasonalScript);
    }
  })();

  function getStoredTheme() {
    try {
      const value = localStorage.getItem(KEY);
      return value === "light" || value === "dark" ? value : null;
    } catch {
      return null;
    }
  }

  function getSystemTheme() {
    try {
      return window.matchMedia && window.matchMedia("(prefers-color-scheme: dark)").matches
        ? "dark"
        : "light";
    } catch {
      return "light";
    }
  }

  function syncToggleButtons(theme) {
    document.querySelectorAll("[data-maksoft-theme-toggle]").forEach(button => {
      const isDark = theme === "dark";
      const action = isDark ? "Switch to light mode" : "Switch to dark mode";
      button.setAttribute("aria-label", action);
      button.setAttribute("aria-pressed", String(isDark));
      button.title = action;
      const label = button.querySelector("[data-maksoft-theme-label]");
      if (label) label.textContent = isDark ? "Light" : "Night";
    });
  }

  function applyTheme(theme, persist) {
    const next = theme === "dark" ? "dark" : "light";
    root.dataset.theme = next;
    root.style.colorScheme = next;

    if (document.body) {
      document.body.dataset.theme = next;
      document.body.classList.toggle("dark", next === "dark");
      document.body.classList.toggle("light", next === "light");
    }

    const meta = document.querySelector('meta[name="theme-color"]');
    if (meta) meta.content = next === "dark" ? "#0d1117" : "#f5f7fa";
    syncToggleButtons(next);

    if (persist) {
      try {
        localStorage.setItem(KEY, next);
      } catch {
        // The theme remains active for this page view if storage is unavailable.
      }
    }

    document.dispatchEvent(new CustomEvent("maksoft-theme-change", { detail: { theme: next } }));
    return next;
  }

  function toggle() {
    return applyTheme(root.dataset.theme === "dark" ? "light" : "dark", true);
  }

  window.MaksoftTheme = {
    get: () => root.dataset.theme === "dark" ? "dark" : "light",
    apply: theme => applyTheme(theme, true),
    sync: () => applyTheme(getStoredTheme() || getSystemTheme(), false),
    toggle
  };

  // Apply the homepage preference before the tool's own styles are painted.
  applyTheme(getStoredTheme() || root.dataset.theme || getSystemTheme(), false);

  document.addEventListener("DOMContentLoaded", () => applyTheme(root.dataset.theme, false), { once: true });

  // Keep open tools in step when the homepage or another tool changes the preference.
  window.addEventListener("storage", event => {
    if (event.key === KEY) applyTheme(event.newValue || getSystemTheme(), false);
  });

  // Follow the OS only when the visitor has not made a saved choice.
  try {
    const query = window.matchMedia("(prefers-color-scheme: dark)");
    const onSystemChange = event => {
      if (!getStoredTheme()) applyTheme(event.matches ? "dark" : "light", false);
    };
    if (query.addEventListener) query.addEventListener("change", onSystemChange);
    else if (query.addListener) query.addListener(onSystemChange);
  } catch {
    // The manual control and saved preference remain available.
  }

  document.addEventListener("click", event => {
    const button = event.target.closest("[data-maksoft-theme-toggle]");
    if (button) toggle();
  });
})();