(() => {
  "use strict";

  const script = document.currentScript;
  const toolKey = script && script.dataset ? script.dataset.toolKey : "";
  const tools = {
    "bookmark-checker": {
      name: "Bookmarks", version: "4.0", updated: "31 Dec 2026",
      summary: "Your everyday websites, grouped and searchable.",
      steps: [
        "Click a site to open it in a new tab, or pick a group to show only those sites.",
        "Type part of a name and press Enter to open the highlighted result. Use the arrow keys to choose another.",
        "Press / or Ctrl + K to jump to search, and Esc to clear it. The last result searches Google for what you typed."
      ],
      patches: [
        { date: "31 Dec 2026", title: "Bookmarks only", items: ["Removed link checking.", "New grouped layout, keyboard search and phone-friendly icon grid."] },
        { date: "13 Dec 2026", title: "Dashboard redesign", items: ["Redesigned the bookmark checker as a visual grid dashboard."] },
        { date: "13 Dec 2026", title: "Initial tool release", items: ["Added the advanced bookmark checker for importing, inspecting, deduplicating, and exporting bookmarks."] }
      ]
    },
    "marvel-rivals-admin": {
      name: "Marvel Rivals Roster Admin", version: "1.0", updated: "1 Dec 2026",
      summary: "Admin dashboard for reviewing the Marvel Rivals hero roster and monitoring roster update scans.",
      steps: [
        "Review the current hero roster and use the search field to find heroes.",
        "Use the roster update controls to start or review a scan.",
        "Check the latest scan status and timestamp before relying on roster data."
      ],
      patches: [
        { date: "1 Dec 2026", title: "Roster card improvements", items: ["Fixed hero avatar card layout and added fallback initials when an avatar is unavailable."] },
        { date: "30 Nov 2026", title: "Admin workflow permissions", items: ["Added the GitHub Actions permission setup needed by the roster admin workflow."] },
        { date: "30 Nov 2026", title: "Initial tool release", items: ["Added the Marvel Rivals roster updater and admin dashboard."] }
      ]
    },
    "marvel-rivals-randomizer": {
      name: "Marvel Rivals Team Randomizer", version: "1.0", updated: "1 Dec 2026",
      summary: "Build a six-player Marvel Rivals team, randomize team composition, reveal hero cards, and save squad setups.",
      steps: [
        "Add the players to the six-player team and choose the available squad or composition options.",
        "Run the randomizer to generate the team and reveal the hero cards.",
        "Use the squad manager to save and restore your squad setup in this browser."
      ],
      patches: [
        { date: "1 Dec 2026", title: "Local squad saving restored", items: ["Restored browser-local squad saving after the shared-squad backend experiment."] },
        { date: "1 Dec 2026", title: "Squad sharing backend", items: ["Added a Supabase backend for online shared squads."] },
        { date: "1 Dec 2026", title: "Team spin refinements", items: ["Updated the spinner to cycle all three role colours.", "Removed the duplicate option and adjusted the team spin timing.", "Removed the spinning text from the role-colour spinner."] },
        { date: "1 Dec 2026", title: "Hero card reveal updates", items: ["Replaced the gold reveal with a 3D hero-card flip.", "Added the ability to flip hero cards back to the player role."] },
        { date: "1 Dec 2026", title: "Initial team and reveal workflow", items: ["Added shared squad setup and hero reveal cards."] }
      ]
    },
    "new-joiner-training": {
      name: "New Joiner Training Monitor", version: "1.0", updated: "10 Dec 2026",
      summary: "Shared workspace for training setup, job-wise SOP coverage, daily training-hour logging, and trainer or observer follow-up.",
      steps: [
        "Complete the training setup details for the new joiner.",
        "Use the job-wise checklist to track SOP coverage and training checkpoints.",
        "Record daily hours and review trainer responsibility and observer follow-up."
      ],
      patches: [
        { date: "10 Dec 2026", title: "Initial tool release", items: ["Added the shared New Joiner Training Monitor.", "Included training setup, job-wise SOP coverage, daily hour logging, and trainer or observer follow-up sections."] }
      ]
    },
    "obs-scene": {
      name: "OBS Scene Library", version: "1.0", updated: "8 Dec 2026",
      summary: "Browse the PTTG OBS scene collection, use resolution presets, and open or copy scene links.",
      steps: [
        "Browse the available scene cards and open the scene you want to use.",
        "Choose a resolution preset that matches your OBS canvas or output setup.",
        "Copy the scene link when you need to share or open it elsewhere."
      ],
      patches: [
        { date: "8 Dec 2026", title: "Mobile layout fix", items: ["Fixed overflow in the resolution preset buttons on mobile screens."] },
        { date: "7 Dec 2026", title: "Scene library expansion", items: ["Added eight new PTTG scenes, including Stream Ending.", "Styled scene format labels as compact pills."] },
        { date: "7 Dec 2026", title: "Resolution and navigation improvements", items: ["Added OBS resolution presets and copyable scene links.", "Made the full scene card open its scene in a new tab."] },
        { date: "7 Dec 2026", title: "Initial tool release", items: ["Added the responsive OBS Scene library."] }
      ]
    },
    "windows-post-install": {
      name: "Windows Post-Install Setup", version: "1.0", updated: "13 Dec 2026",
      summary: "Windows setup workspace for optional system actions, app installs, driver links, and the personal PC profile.",
      steps: [
        "Review each Windows setup section and select only the actions or applications you need.",
        "Use the app and command controls to prepare the corresponding install or setup commands.",
        "Review generated commands before running them, especially actions that change Windows settings or drivers."
      ],
      patches: [
        { date: "13 Dec 2026", title: "Audio command reliability", items: ["Fixed PowerShell quoting in the audio setup command.", "Fixed the JavaScript command boundary so the generated command is passed correctly."] },
        { date: "10 Dec 2026", title: "INZONE Buds guide", items: ["Added the INZONE Buds spatial sound setup guide.", "Replaced the earlier guide with a recommended audio settings table."] },
        { date: "8 Dec 2026", title: "Application list update", items: ["Added VLC Media Player to the Windows post-install app list."] },
        { date: "7 Dec 2026", title: "Personal PC profile", items: ["Added The Dark Hero X570 profile with audio and AMD driver guidance.", "Updated the audio whitelist script and protected-device list.", "Added app selection and custom winget commands, and made copy buttons respect selected apps."] },
        { date: "6 Dec 2026", title: "Application runtime updates", items: ["Added Brave Browser and Microsoft Edge WebView2 Runtime to the app install list."] }
      ]
    },
    "windows-unattend-builder": {
      name: "Windows Unattend Builder", version: "1.0", updated: "6 Dec 2026",
      summary: "Configure supported Windows setup options, review the generated unattended-installation XML, and download the resulting file.",
      steps: [
        "Review the available Windows setup features and choose the options you want to include.",
        "Check the generated XML preview before downloading it.",
        "The tool version shown here is separate from the Windows ProductVersion or TargetReleaseVersion settings in the generated configuration."
      ],
      patches: [
        { date: "6 Dec 2026", title: "Download filename fix", items: ["Kept the Windows unattended XML download filename exact."] },
        { date: "4 Dec 2026", title: "Memory Integrity option", items: ["Refined the Memory Integrity option in the Unattend Builder."] },
        { date: "4 Dec 2026", title: "Initial tool release", items: ["Added the Windows Unattend Builder tool."] }
      ]
    }
  };

  const entry = tools[toolKey];
  if (!entry || !document.body) return;
  if (document.querySelector(".mh-meta-footer, .app-footer, #mkStock21OpenPatch")) return;

  function node(tag, className, text) {
    const el = document.createElement(tag);
    if (className) el.className = className;
    if (text !== undefined) el.textContent = text;
    return el;
  }

  function foregroundIsLight() {
    const match = getComputedStyle(document.body).color.match(/[\d.]+/g);
    if (!match || match.length < 3) return false;
    const rgb = match.slice(0, 3).map(Number).map(value => {
      const channel = value / 255;
      return channel <= 0.04045 ? channel / 12.92 : Math.pow((channel + 0.055) / 1.055, 2.4);
    });
    return 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2] > 0.58;
  }

  const theme = foregroundIsLight() ? "dark" : "light";
  const style = node("style");
  style.id = "mk-meta-widget-styles";
  style.textContent = [
    ".mk-meta-footer{box-sizing:border-box;width:calc(100% - 32px);max-width:1400px;margin:26px auto 10px;padding:16px 10px 18px;border-top:1px solid rgba(148,163,184,.34);display:flex;flex-direction:column;align-items:center;gap:7px;color:#64748b;text-align:center;font:12px/1.65 Inter,ui-sans-serif,system-ui,'Segoe UI',sans-serif}",
    ".mk-meta-footer[data-theme='dark']{color:#aab7c8;border-top-color:rgba(148,163,184,.28)}",
    ".mk-meta-credit{font-weight:750;color:inherit}",
    ".mk-meta-links{display:flex;justify-content:center;align-items:center;flex-wrap:wrap;gap:9px}",
    ".mk-meta-sep{opacity:.65}",
    ".mk-meta-footer .mk-meta-action{appearance:none!important;border:0!important;background:transparent!important;color:#2563eb!important;padding:0!important;margin:0!important;font:inherit!important;font-weight:750!important;text-decoration:underline;text-underline-offset:3px;cursor:pointer;box-shadow:none!important}",
    ".mk-meta-footer[data-theme='dark'] .mk-meta-action{color:#8fc3ff!important}",
    ".mk-meta-footer .mk-meta-action:hover{filter:brightness(1.18)}",
    ".mk-meta-backdrop{position:fixed;inset:0;z-index:2147483646;display:flex;align-items:center;justify-content:center;padding:18px;background:rgba(2,6,23,.78);box-sizing:border-box}",
    ".mk-meta-backdrop[hidden]{display:none!important}",
    ".mk-meta-dialog{box-sizing:border-box;width:min(100%,660px);max-height:min(82vh,760px);overflow:auto;padding:24px;border:1px solid #dce3ec;border-radius:16px;background:#fff;color:#273449;box-shadow:0 24px 70px rgba(0,0,0,.42);font:14px/1.6 Inter,ui-sans-serif,system-ui,'Segoe UI',sans-serif}",
    ".mk-meta-backdrop[data-theme='dark'] .mk-meta-dialog{background:#121b29;color:#e5edf7;border-color:#36465c}",
    ".mk-meta-dialog:focus{outline:none}",
    ".mk-meta-dialog-header{display:flex;justify-content:space-between;align-items:flex-start;gap:14px;margin-bottom:7px}",
    ".mk-meta-dialog h2{margin:0;color:#1f5f9e;font-size:21px;line-height:1.3}",
    ".mk-meta-backdrop[data-theme='dark'] .mk-meta-dialog h2{color:#8fc3ff}",
    ".mk-meta-dialog h3{margin:0 0 5px;color:#304257;font-size:15px}",
    ".mk-meta-backdrop[data-theme='dark'] .mk-meta-dialog h3{color:#e5edf7}",
    ".mk-meta-intro{margin:8px 0 16px;color:#59697d;font-size:13px;line-height:1.65}",
    ".mk-meta-backdrop[data-theme='dark'] .mk-meta-intro{color:#bac7d7}",
    ".mk-meta-close{appearance:none!important;flex:0 0 auto;border:1px solid #d8e0e9!important;border-radius:9px!important;background:#f0f4f8!important;color:#273449!important;padding:5px 10px!important;font-size:20px!important;line-height:1.2;cursor:pointer;box-shadow:none!important}",
    ".mk-meta-backdrop[data-theme='dark'] .mk-meta-close{border-color:#43536a!important;background:#202c3d!important;color:#f4f7fb!important}",
    ".mk-meta-section{margin-top:12px;padding:14px 15px;border:1px solid #e0e6ed;border-left:3px solid #3b82c4;border-radius:10px;background:#f7f9fc}",
    ".mk-meta-backdrop[data-theme='dark'] .mk-meta-section{background:#182435;border-color:#35465b;border-left-color:#6aa8e5}",
    ".mk-meta-section ul{margin:7px 0 0;padding-left:20px;color:#536276;line-height:1.7}",
    ".mk-meta-backdrop[data-theme='dark'] .mk-meta-section ul{color:#c4cfdd}",
    ".mk-meta-section li+li{margin-top:4px}",
    ".mk-meta-date{display:block;margin:2px 0 8px;color:#8491a2;font-size:11px;font-weight:650}",
    "@media(max-width:560px){.mk-meta-footer{width:calc(100% - 24px);margin-top:20px}.mk-meta-dialog{padding:18px}.mk-meta-links{gap:7px}}",
    "@media(prefers-reduced-motion:reduce){.mk-meta-action{transition:none!important}}"
  ].join("\n");
  document.head.appendChild(style);

  function makeModal(id, titleText, introText) {
    const backdrop = node("div", "mk-meta-backdrop");
    backdrop.id = id;
    backdrop.dataset.theme = theme;
    backdrop.hidden = true;
    const dialog = node("section", "mk-meta-dialog");
    dialog.setAttribute("role", "dialog");
    dialog.setAttribute("aria-modal", "true");
    dialog.setAttribute("aria-labelledby", id + "Title");
    dialog.setAttribute("aria-describedby", id + "Intro");
    dialog.tabIndex = -1;
    const header = node("div", "mk-meta-dialog-header");
    const title = node("h2", "", titleText);
    title.id = id + "Title";
    const close = node("button", "mk-meta-close", "×");
    close.type = "button";
    close.setAttribute("aria-label", "Close " + titleText.toLowerCase());
    close.dataset.mkMetaClose = "true";
    header.append(title, close);
    const intro = node("p", "mk-meta-intro", introText);
    intro.id = id + "Intro";
    dialog.append(header, intro);
    backdrop.appendChild(dialog);
    document.body.appendChild(backdrop);
    return { backdrop, dialog };
  }

  const footer = node("footer", "mk-meta-footer");
  footer.dataset.theme = theme;
  footer.appendChild(node("div", "mk-meta-credit", "Created by Mahendran Selvaraj"));
  const links = node("div", "mk-meta-links");
  const infoButton = node("button", "mk-meta-action", "Info");
  infoButton.type = "button";
  infoButton.setAttribute("aria-haspopup", "dialog");
  infoButton.setAttribute("aria-controls", "mkMetaInfo");
  const version = node("span", "", "Version " + entry.version);
  const updated = node("span", "", "Updated " + entry.updated);
  const patchButton = node("button", "mk-meta-action", "Patch Notes");
  patchButton.type = "button";
  patchButton.setAttribute("aria-haspopup", "dialog");
  patchButton.setAttribute("aria-controls", "mkMetaPatch");
  links.append(infoButton, node("span", "mk-meta-sep", "|"), version, node("span", "mk-meta-sep", "|"), updated, node("span", "mk-meta-sep", "|"), patchButton);
  footer.appendChild(links);

  const infoModal = makeModal("mkMetaInfo", entry.name + " — How to Use", entry.summary);
  const infoList = node("article", "mk-meta-section");
  infoList.appendChild(node("h3", "", "Quick guide"));
  const steps = node("ul");
  entry.steps.forEach(step => steps.appendChild(node("li", "", step)));
  infoList.appendChild(steps);
  infoModal.dialog.appendChild(infoList);

  const patchModal = makeModal("mkMetaPatch", entry.name + " — Patch Notes & History", "Tool version " + entry.version + ". Recent changes recorded in the repository are listed below.");
  entry.patches.forEach(patch => {
    const article = node("article", "mk-meta-section");
    article.appendChild(node("h3", "", patch.title));
    article.appendChild(node("time", "mk-meta-date", patch.date));
    const items = node("ul");
    patch.items.forEach(item => items.appendChild(node("li", "", item)));
    article.appendChild(items);
    patchModal.dialog.appendChild(article);
  });

  let activeModal = null;
  let previousFocus = null;
  let previousOverflow = "";
  function openModal(modal, trigger) {
    if (activeModal) closeModal(false);
    previousFocus = trigger || document.activeElement;
    previousOverflow = document.body.style.overflow;
    document.body.style.overflow = "hidden";
    activeModal = modal;
    modal.backdrop.hidden = false;
    modal.dialog.focus();
  }
  function closeModal(restoreFocus = true) {
    if (!activeModal) return;
    activeModal.backdrop.hidden = true;
    activeModal = null;
    document.body.style.overflow = previousOverflow;
    if (restoreFocus && previousFocus && typeof previousFocus.focus === "function") previousFocus.focus();
  }

  infoButton.addEventListener("click", () => openModal(infoModal, infoButton));
  patchButton.addEventListener("click", () => openModal(patchModal, patchButton));
  [infoModal.backdrop, patchModal.backdrop].forEach(backdrop => {
    backdrop.addEventListener("click", event => {
      if (event.target === backdrop || event.target.closest("[data-mk-meta-close]")) closeModal();
    });
  });
  document.addEventListener("keydown", event => {
    if (event.key === "Escape" && activeModal) closeModal();
  });

  document.body.appendChild(footer);
})();