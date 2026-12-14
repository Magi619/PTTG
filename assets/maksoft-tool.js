(() => {
  "use strict";

  const body = document.body;
  if (!body) return;

  // Identify the tool without changing its existing application UI.
  let tool = "unknown";
  const has = id => !!document.getElementById(id);

  if (has("productList")) tool = "stock";
  else if (has("input") && has("result") && has("status") && document.querySelector(".table-wrap")) tool = "stock21";
  else if (has("inp-title") && document.querySelector(".wrap")) tool = "event";
  else if (has("excelTable")) tool = "akamai";
  else if (has("resultTable")) tool = "monthly";
  else if (has("pdfFile")) tool = "pageturner";
  else if (has("work-canvas")) tool = "photoshop";
  else if (has("codeInput")) tool = "gift";
  else if (has("editor")) tool = "mini";
  else if (has("inputsPanel")) tool = "landing";
  else if (has("colorPicker") && has("canvas")) tool = "frame";
  else if (has("obsSceneGrid")) tool = "obsscene";
  else if (document.querySelector(".connection-state")) tool = "inzone";

  const pagePath = window.location.pathname.toLowerCase();
  if (pagePath.includes("/tools/bookmark-checker/")) tool = "bookmark-checker";
  else if (pagePath.includes("/tools/explore-later/")) tool = "explore-later";
  else if (pagePath.includes("/tools/windows-post-install/")) tool = "windows-post-install";
  else if (pagePath.includes("/tools/windows-unattend-builder/")) tool = "windows-unattend-builder";
  else if (pagePath.includes("/tools/new-joiner-training/")) tool = "new-joiner-training";
  else if (pagePath.includes("/tools/marvel-rivals/admin/")) tool = "marvel-rivals-admin";
  else if (pagePath.includes("/tools/marvel-rivals/randomizer/")) tool = "marvel-rivals-randomizer";

  body.setAttribute("data-maksoft-tool", tool);

  const runningScript = document.currentScript ||
    Array.from(document.scripts).find(item => /maksoft-tool\.js(?:\?|$)/i.test(item.src));
  const homeUrl = new URL("../index.html", runningScript && runningScript.src ? runningScript.src : window.location.href).href;
  const homeLocation = new URL(homeUrl);

  function pointsToMaksoftHome(anchor) {
    const raw = anchor.getAttribute("href");
    if (!raw) return false;
    try {
      const target = new URL(raw, window.location.href);
      return target.origin === homeLocation.origin &&
        (target.pathname === homeLocation.pathname || target.pathname === homeLocation.pathname.replace(/index\.html$/i, ""));
    } catch {
      return false;
    }
  }

  // Remove page-specific versions of the global back link and old Maksoft wordmarks.
  body.querySelectorAll("a").forEach(anchor => {
    const label = (anchor.textContent || "").replace(/\s+/g, " ").trim();
    const isOldNavigation = anchor.matches(
      "a.html-tools-hub-link, a.mk-stock21-back, a.hub-link, a.home-link"
    );
    const isOldHomeBrand = pointsToMaksoftHome(anchor) &&
      (anchor.matches(".brand") || /maksoft|my html tools|all tools|home/i.test(label));

    if (isOldNavigation || isOldHomeBrand) anchor.remove();
  });

  body.querySelectorAll(".brand").forEach(brand => {
    const label = (brand.textContent || "").replace(/\s+/g, " ").trim();
    if (/maksoft|part time tamil gaming|pttg tool collection/i.test(label)) brand.remove();
  });

  // Use the site's lowercase "maksoft" mark and one consistent All tools position.
  if (body.querySelector(".mk-tool-global-nav")) return;

  const originalPaddingTop = parseFloat(getComputedStyle(body).paddingTop) || 0;
  body.style.setProperty("--mk-tool-original-padding-top", originalPaddingTop + "px");

  const styles = document.createElement("style");
  styles.id = "mk-tool-global-nav-styles";
  styles.textContent = `
    .mk-tool-global-nav{
      position:fixed;inset:0 0 auto;z-index:2147483000;height:60px;
      display:flex;align-items:center;justify-content:center;
      padding:0 20px;border-bottom:1px solid rgba(148,163,184,.24);
      background:rgba(255,255,255,.92);color:#171719;
      -webkit-backdrop-filter:saturate(180%) blur(18px);
      backdrop-filter:saturate(180%) blur(18px);
      box-sizing:border-box;font-family:Inter,ui-sans-serif,system-ui,"Segoe UI",sans-serif;
    }
    .mk-tool-global-nav[data-theme="dark"]{
      background:rgba(13,17,23,.92);color:#edf1f7;border-bottom-color:rgba(148,163,184,.2);
    }
    .mk-tool-global-inner{
      width:min(1280px,100%);height:100%;margin:0 auto;display:flex;align-items:center;
      gap:12px;box-sizing:border-box;
    }
    .mk-tool-global-brand{
      display:inline-flex;align-items:center;gap:10px;min-width:0;
      color:inherit!important;text-decoration:none!important;
      font:800 18px/1 Manrope,Inter,ui-sans-serif,system-ui,sans-serif;
      letter-spacing:-.8px;white-space:nowrap;
    }
    .mk-tool-global-mark{
      display:grid;place-items:center;flex:0 0 29px;width:29px;height:29px;
      border-radius:9px;background:#111;color:#fff;
      font:800 20px/1 Manrope,Inter,ui-sans-serif,system-ui,sans-serif;
      letter-spacing:-2px;padding:0 2px 3px 0;box-sizing:border-box;
    }
    .mk-tool-global-nav[data-theme="dark"] .mk-tool-global-mark{background:#e8edf5;color:#111820}
    .mk-tool-global-spacer{flex:1 1 auto}
    .mk-tool-global-actions{display:flex;align-items:center;gap:9px}
    .mk-tool-global-back{
      display:inline-flex;align-items:center;justify-content:center;gap:8px;min-height:36px;
      padding:0 14px;border:1px solid #e2e5ea;border-radius:999px;
      background:rgba(255,255,255,.76);color:#344054!important;
      text-decoration:none!important;font-size:12px;font-weight:750;white-space:nowrap;
      transition:background .18s ease,border-color .18s ease,transform .18s ease;
    }
    .mk-tool-global-nav[data-theme="dark"] .mk-tool-global-back{
      border-color:#354154;background:rgba(255,255,255,.045);color:#e1e8f2!important;
    }
    .mk-tool-global-back:hover{background:#f2f4f7;border-color:#c8d0db;transform:translateY(-1px)}
    .mk-tool-global-nav[data-theme="dark"] .mk-tool-global-back:hover{background:#202a38;border-color:#52627a}
    .mk-tool-global-back svg{width:14px;height:14px;flex:0 0 14px}
    .mk-tool-global-actions #copyAll{margin:0!important}
    :root{--mk-tool-global-header-height:60px}
    body{padding-top:calc(var(--mk-tool-original-padding-top,0px) + var(--mk-tool-global-header-height))!important}
    @media(max-width:520px){
      .mk-tool-global-nav{height:56px;padding:0 12px}
      .mk-tool-global-brand{font-size:16px;gap:8px}
      .mk-tool-global-mark{width:27px;height:27px;flex-basis:27px;font-size:18px}
      .mk-tool-global-back{min-height:34px;padding:0 11px;font-size:11px}
      .mk-tool-global-back svg{width:13px;height:13px;flex-basis:13px}
      :root{--mk-tool-global-header-height:56px}
    }
    @media(prefers-reduced-motion:reduce){.mk-tool-global-back{transition:none}}
  `;
  document.head.appendChild(styles);

  const darkTheme = document.documentElement.dataset.theme === "dark";

  const nav = document.createElement("header");
  nav.className = "mk-tool-global-nav";
  nav.dataset.theme = darkTheme ? "dark" : "light";
  nav.setAttribute("aria-label", "Maksoft navigation");

  const inner = document.createElement("div");
  inner.className = "mk-tool-global-inner";

  const brand = document.createElement("a");
  brand.className = "mk-tool-global-brand";
  brand.href = homeUrl;
  brand.setAttribute("aria-label", "Maksoft home");
  const mark = document.createElement("span");
  mark.className = "mk-tool-global-mark";
  mark.textContent = "m";
  const wordmark = document.createElement("span");
  wordmark.textContent = "maksoft";
  brand.append(mark, wordmark);

  const spacer = document.createElement("span");
  spacer.className = "mk-tool-global-spacer";
  spacer.setAttribute("aria-hidden", "true");

  const actions = document.createElement("div");
  actions.className = "mk-tool-global-actions";

  // Keep the Windows Post-Install page's Copy All action in the shared top bar.
  const copyAll = body.querySelector("#copyAll");
  if (copyAll) actions.appendChild(copyAll);

  const themeToggle = document.createElement("button");
  themeToggle.type = "button";
  themeToggle.className = "mk-tool-theme-toggle";
  themeToggle.setAttribute("data-maksoft-theme-toggle", "");
  themeToggle.innerHTML = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M20.4 15.3A8.6 8.6 0 0 1 8.7 3.6 8.7 8.7 0 1 0 20.4 15.3Z"/></svg><span data-maksoft-theme-label>Night</span>';
  actions.appendChild(themeToggle);

  function syncNavigationTheme() {
    const theme = document.documentElement.dataset.theme === "dark" ? "dark" : "light";
    nav.dataset.theme = theme;
    themeToggle.setAttribute("aria-pressed", String(theme === "dark"));
    themeToggle.setAttribute("aria-label", theme === "dark" ? "Switch to light mode" : "Switch to dark mode");
    themeToggle.title = theme === "dark" ? "Switch to light mode" : "Switch to dark mode";
    const label = themeToggle.querySelector("[data-maksoft-theme-label]");
    if (label) label.textContent = theme === "dark" ? "Light" : "Night";
    const icon = themeToggle.querySelector("svg");
    if (icon) icon.innerHTML = theme === "dark"
      ? '<circle cx="12" cy="12" r="4"/><path d="M12 2v2m0 16v2M4.93 4.93l1.42 1.42m11.3 11.3 1.42 1.42M2 12h2m16 0h2M4.93 19.07l1.42-1.42m11.3-11.3 1.42-1.42"/>'
      : '<path d="M20.4 15.3A8.6 8.6 0 0 1 8.7 3.6 8.7 8.7 0 1 0 20.4 15.3Z"/>';
  }
  syncNavigationTheme();
  document.addEventListener("maksoft-theme-change", syncNavigationTheme);

  const back = document.createElement("a");
  back.className = "mk-tool-global-back";
  back.href = homeUrl;
  back.setAttribute("aria-label", "Back to all Maksoft tools");
  back.innerHTML = '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="m15 18-6-6 6-6"/><path d="M20 12H9"/></svg><span>All tools</span>';

  actions.appendChild(back);
  inner.append(brand, spacer, actions);
  nav.appendChild(inner);
  body.insertBefore(nav, body.firstChild);

  // Keep any remaining page-specific sticky header below the fixed Maksoft bar.
  body.querySelectorAll("header:not(.mk-tool-global-nav)").forEach(header => {
    const position = getComputedStyle(header).position;
    if (position === "sticky" || position === "fixed") header.style.setProperty("top", "var(--mk-tool-global-header-height)", "important");
  });

  // Remove the now-empty Windows Post-Install header after moving its Copy All button.
  const emptyHeader = body.querySelector(":scope > header:not(.mk-tool-global-nav)");
  if (emptyHeader && !emptyHeader.querySelector("a,button,input,select,textarea") &&
      !emptyHeader.textContent.trim()) emptyHeader.remove();
})();