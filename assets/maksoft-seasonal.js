(() => {
  "use strict";
  if (window.MaksoftSeasonal) return;

  const root = document.documentElement;
  const STORAGE_KEY = "maksoft:seasonal";
  const MONTHS = [
    {id:"newyear",name:"New Year",icon:"✦",effect:"confetti"},
    {id:"valentine",name:"Valentine Season",icon:"♥",effect:"hearts"},
    {id:"bloom",name:"Spring Bloom",icon:"✿",effect:"petals"},
    {id:"earth",name:"Earth & Renewal",icon:"❧",effect:"leaves"},
    {id:"summer",name:"Summer Glow",icon:"☀",effect:"sparkles"},
    {id:"monsoon",name:"Monsoon Mood",icon:"〰",effect:"rain"},
    {id:"ocean",name:"Ocean Calm",icon:"〜",effect:"bubbles"},
    {id:"freedom",name:"Freedom & Tricolour",icon:"✦",effect:"tricolour"},
    {id:"harvest",name:"Harvest Glow",icon:"✿",effect:"petals"},
    {id:"autumn",name:"Autumn Nights",icon:"✧",effect:"leaves"},
    {id:"golden",name:"Golden November",icon:"✦",effect:"sparkles"},
    {id:"winter",name:"Christmas Magic",icon:"❄",effect:"snow"}
  ];

  function thirdSunday(year, monthIndex) {
    const firstDay = new Date(year, monthIndex, 1).getDay();
    const firstSunday = 1 + ((7 - firstDay) % 7);
    return firstSunday + 14;
  }

  function dateKey(year, month, day) {
    return year + "-" + String(month).padStart(2,"0") + "-" + String(day).padStart(2,"0");
  }

  function getSeason(date) {
    const year = date.getFullYear();
    const month = date.getMonth() + 1;
    const day = date.getDate();
    const dateStamp = dateKey(year,month,day);

    if (month === 1 && day >= 14 && day <= 17) {
      return {id:"pongal",name:"Pongal Days",icon:"☀",effect:"petals",note:"Harvest, gratitude and fresh beginnings"};
    }
    if (month === 1 && day === 26) {
      return {id:"republic",name:"Republic Day",icon:"🇮🇳",effect:"tricolour",note:"A subtle tricolour celebration"};
    }
    if (month === 2 && day === 14) {
      return {id:"valentine",name:"Valentine’s Day",icon:"♥",effect:"hearts",note:"A little warmth and colour"};
    }
    if (month === 3 && day === 8) {
      return {id:"womens",name:"International Women’s Day",icon:"✿",effect:"petals",note:"Celebrating women’s achievements"};
    }
    if (month === 3 && (dateStamp === "2026-03-04" || dateStamp === "2027-03-23")) {
      return {id:"holi",name:"Holi",icon:"✦",effect:"confetti",note:"A bright festival of colour"};
    }
    if (month === 4 && day === 22) {
      return {id:"environment",name:"Earth Day",icon:"♧",effect:"leaves",note:"Small steps for a greener planet"};
    }
    if (month === 5 && day === 1 + ((7 - new Date(year,4,1).getDay()) % 7) + 7) {
      return {id:"womens",name:"Mother’s Day",icon:"♥",effect:"hearts",note:"A day to appreciate care and kindness"};
    }
    if (month === 6 && day === 5) {
      return {id:"environment",name:"World Environment Day",icon:"♧",effect:"leaves",note:"A greener, cleaner future"};
    }
    if (month === 6 && day === thirdSunday(year,5)) {
      return {id:"fathers",name:"Father’s Day",icon:"✦",effect:"sparkles",note:"Celebrating fathers and father figures"};
    }
    if (month === 8 && day === 15) {
      return {id:"independence",name:"Independence Day",icon:"🇮🇳",effect:"tricolour",note:"A quiet tricolour celebration"};
    }

    const diwaliDates = ["2026-11-08","2027-10-29"];
    const holiDiwaliDate = diwaliDates.find(value => {
      const eventDate = new Date(value + "T00:00:00");
      const delta = Math.round((new Date(year,month-1,day) - eventDate) / 86400000);
      return Math.abs(delta) <= 1;
    });
    if (holiDiwaliDate) {
      return {id:"diwali",name:"Diwali Lights",icon:"✧",effect:"glow",note:"Warm lights and festive sparkle"};
    }
    if (month === 10 && day >= 29) {
      return {id:"halloween",name:"Halloween Nights",icon:"☾",effect:"spooky",note:"A playful, low-key spooky season"};
    }
    if (month === 11 && day === 19) {
      return {
        id:"mens",name:"International Men’s Day",icon:"✦",effect:"laurel",
        note:year === 2026 ? "The Future Is Everyone" : "Positive role models, well-being and inclusion"
      };
    }
    if (month === 12 && day >= 20 && day <= 26) {
      return {id:"christmas",name:"Christmas Week",icon:"❄",effect:"snow",note:"Snowfall, warm lights and festive details"};
    }

    const base = MONTHS[month-1];
    return {id:base.id,name:base.name,icon:base.icon,effect:base.effect,note:"A new Maksoft look for this month"};
  }

  let enabled = true;
  let current = null;
  let canvas = null;
  let ctx = null;
  let particles = [];
  let frameId = 0;
  let lastDate = "";
  let button = null;
  let label = null;
  let motionQuery = null;
  let reduceMotion = false;

  function readPreference() {
    try { return localStorage.getItem(STORAGE_KEY); } catch (_) { return null; }
  }
  function savePreference(value) {
    try { localStorage.setItem(STORAGE_KEY,value ? "1" : "0"); } catch (_) {}
  }

  function setDataAttributes() {
    root.dataset.season = current ? current.id : "off";
    root.dataset.seasonEnabled = enabled ? "true" : "false";
    root.dataset.seasonName = current ? current.name : "";
    if (document.body) {
      document.body.dataset.season = current ? current.id : "off";
      document.body.dataset.seasonEnabled = enabled ? "true" : "false";
    }
  }

  function updateButton() {
    if (!button || !current) return;
    button.setAttribute("aria-pressed",String(enabled));
    button.setAttribute("aria-label",enabled ? "Turn seasonal theme off" : "Turn seasonal theme on");
    button.title = enabled
      ? "Seasonal theme: " + current.name + ". Select to turn it off."
      : "Seasonal theme is off. Select to turn it on.";
    const icon = button.querySelector(".mk-seasonal-toggle-icon");
    if (icon) icon.textContent = enabled ? current.icon : "✦";
    if (label) label.textContent = enabled ? "Season On" : "Season Off";
  }

  function createButton() {
    if (button || !document.body) return;
    button = document.createElement("button");
    button.type = "button";
    button.className = "mk-seasonal-toggle";
    button.setAttribute("aria-pressed","true");
    const icon = document.createElement("span");
    icon.className = "mk-seasonal-toggle-icon";
    icon.setAttribute("aria-hidden","true");
    icon.textContent = "✦";
    label = document.createElement("span");
    label.className = "mk-seasonal-label";
    label.textContent = "Season On";
    button.append(icon,label);
    button.addEventListener("click",() => {
      enabled = !enabled;
      savePreference(enabled);
      applySeason();
    });

    const navActions = document.querySelector(".nav-actions");
    const themeButton = document.getElementById("themeToggle");
    if (navActions && themeButton) {
      themeButton.insertAdjacentElement("afterend",button);
    } else {
      button.classList.add("mk-seasonal-floating");
      document.body.appendChild(button);
    }
  }

  function readColors() {
    const style = getComputedStyle(root);
    return {
      first: style.getPropertyValue("--mk-season-particle").trim() || "#a9c8ee",
      second: style.getPropertyValue("--mk-season-particle-2").trim() || "#f2c66f"
    };
  }

  function resizeCanvas() {
    if (!canvas || !ctx) return;
    const width = Math.max(1,window.innerWidth);
    const height = Math.max(1,window.innerHeight);
    const ratio = Math.min(window.devicePixelRatio || 1,1.5);
    canvas.width = Math.round(width * ratio);
    canvas.height = Math.round(height * ratio);
    canvas.style.width = width + "px";
    canvas.style.height = height + "px";
    ctx.setTransform(ratio,0,0,ratio,0,0);
    resetParticles(width,height);
    drawFrame(false);
  }

  function resetParticles(width,height) {
    const count = reduceMotion ? 18 : (width < 650 ? 22 : 38);
    particles = [];
    for (let i=0;i<count;i++) {
      particles.push({
        x:Math.random()*width,
        y:Math.random()*height,
        size:2+Math.random()*4,
        speed:.25+Math.random()*.75,
        drift:(Math.random()-.5)*.5,
        phase:Math.random()*Math.PI*2,
        alpha:.22+Math.random()*.36,
        angle:Math.random()*Math.PI*2,
        colour:Math.random()>.48 ? readColors().first : readColors().second
      });
    }
  }

  function drawHeart(x,y,size) {
    ctx.beginPath();
    ctx.moveTo(x,y+size*.35);
    ctx.bezierCurveTo(x-size*1.1,y-size*.35,x-size*.65,y-size*.95,x,y-size*.25);
    ctx.bezierCurveTo(x+size*.65,y-size*.95,x+size*1.1,y-size*.35,x,y+size*.35);
    ctx.fill();
  }

  function drawParticle(p,effect) {
    ctx.save();
    ctx.globalAlpha = p.alpha;
    ctx.translate(p.x,p.y);
    ctx.rotate(p.angle);
    ctx.fillStyle = p.colour;
    ctx.strokeStyle = p.colour;
    ctx.lineWidth = Math.max(1,p.size*.28);

    if (effect === "rain") {
      ctx.beginPath(); ctx.moveTo(0,0); ctx.lineTo(-p.size*.35,p.size*2.4); ctx.stroke();
    } else if (effect === "bubbles") {
      ctx.beginPath(); ctx.arc(0,0,p.size,0,Math.PI*2); ctx.stroke();
    } else if (effect === "hearts") {
      drawHeart(0,0,p.size*1.25);
    } else if (effect === "petals" || effect === "leaves") {
      ctx.beginPath(); ctx.ellipse(0,0,p.size*.55,p.size*1.3,0,0,Math.PI*2); ctx.fill();
      if (effect === "leaves") {
        ctx.globalAlpha = p.alpha*.7;
        ctx.beginPath(); ctx.moveTo(-p.size*.35,0); ctx.lineTo(p.size*.35,0); ctx.stroke();
      }
    } else if (effect === "snow") {
      for (let arm=0;arm<3;arm++) {
        ctx.rotate(Math.PI/3);
        ctx.beginPath(); ctx.moveTo(-p.size,0); ctx.lineTo(p.size,0); ctx.stroke();
      }
      ctx.beginPath(); ctx.arc(0,0,p.size*.28,0,Math.PI*2); ctx.fill();
    } else if (effect === "confetti" || effect === "tricolour") {
      ctx.fillRect(-p.size*.45,-p.size*1.3,p.size*.9,p.size*2.6);
    } else if (effect === "glow" || effect === "spooky" || effect === "laurel") {
      ctx.beginPath();
      ctx.moveTo(0,-p.size*1.3); ctx.lineTo(p.size*.35,-p.size*.35);
      ctx.lineTo(p.size*1.3,0); ctx.lineTo(p.size*.35,p.size*.35);
      ctx.lineTo(0,p.size*1.3); ctx.lineTo(-p.size*.35,p.size*.35);
      ctx.lineTo(-p.size*1.3,0); ctx.lineTo(-p.size*.35,-p.size*.35);
      ctx.closePath(); ctx.fill();
    } else {
      ctx.beginPath(); ctx.arc(0,0,p.size*.65,0,Math.PI*2); ctx.fill();
    }
    ctx.restore();
  }

  function drawFrame(animate) {
    if (!ctx || !canvas || !enabled || !current) return;
    const width = window.innerWidth;
    const height = window.innerHeight;
    ctx.clearRect(0,0,width,height);
    for (const p of particles) {
      drawParticle(p,current.effect);
      if (animate && !reduceMotion) {
        const speed = current.effect === "rain" ? p.speed*3.2 : p.speed;
        p.y += speed;
        p.x += p.drift + Math.sin(p.phase)*.18;
        p.phase += .012;
        p.angle += .002;
        if (current.effect === "bubbles") {
          p.y -= .8+p.speed;
          if (p.y < -12) { p.y = height+10; p.x = Math.random()*width; }
        } else if (p.y > height+12) {
          p.y = -12; p.x = Math.random()*width;
        }
        if (p.x < -12) p.x = width+10;
        if (p.x > width+12) p.x = -10;
      }
    }
    if (animate && !reduceMotion && enabled && document.visibilityState !== "hidden") {
      frameId = requestAnimationFrame(() => drawFrame(true));
    }
  }

  function startCanvas() {
    if (!document.body) return;
    if (!canvas) {
      canvas = document.createElement("canvas");
      canvas.id = "mk-season-canvas";
      canvas.setAttribute("aria-hidden","true");
      document.body.appendChild(canvas);
      ctx = canvas.getContext("2d",{alpha:true});
    }
    canvas.hidden = false;
    canvas.style.display = "block";
    if (frameId) cancelAnimationFrame(frameId);
    resizeCanvas();
    if (!reduceMotion) frameId = requestAnimationFrame(() => drawFrame(true));
  }

  function stopCanvas() {
    if (frameId) cancelAnimationFrame(frameId);
    frameId = 0;
    if (ctx && canvas) ctx.clearRect(0,0,canvas.width,canvas.height);
    if (canvas) {
      canvas.hidden = true;
      canvas.style.display = "none";
    }
  }

  function applySeason() {
    current = getSeason(new Date());
    setDataAttributes();
    updateButton();
    if (enabled) startCanvas();
    else stopCanvas();
    if (button) {
      button.title = enabled
        ? "Seasonal theme: " + current.name + " — " + current.note + ". Select to turn it off."
        : "Seasonal theme is off. Select to turn it on.";
    }
  }

  function init() {
    if (!document.body) return;
    const saved = readPreference();
    enabled = saved !== "0";
    createButton();
    try {
      motionQuery = window.matchMedia("(prefers-reduced-motion: reduce)");
      reduceMotion = !!motionQuery.matches;
      const onMotionChange = event => {
        reduceMotion = !!event.matches;
        if (enabled) startCanvas();
      };
      if (motionQuery.addEventListener) motionQuery.addEventListener("change",onMotionChange);
      else if (motionQuery.addListener) motionQuery.addListener(onMotionChange);
    } catch (_) {}
    applySeason();
    window.addEventListener("resize",resizeCanvas,{passive:true});
    document.addEventListener("visibilitychange",() => {
      if (!enabled || reduceMotion || !canvas) return;
      if (document.visibilityState === "visible") {
        if (!frameId) frameId = requestAnimationFrame(() => drawFrame(true));
      } else if (frameId) {
        cancelAnimationFrame(frameId);
        frameId = 0;
      }
    });
    window.addEventListener("storage",event => {
      if (event.key === STORAGE_KEY) {
        enabled = event.newValue !== "0";
        applySeason();
      }
    });
    const observer = new MutationObserver(records => {
      if (records.some(record => record.attributeName === "data-theme")) {
        if (enabled) startCanvas();
      }
    });
    observer.observe(root,{attributes:true,attributeFilter:["data-theme"]});
    lastDate = dateKey(new Date().getFullYear(),new Date().getMonth()+1,new Date().getDate());
    window.setInterval(() => {
      const now = new Date();
      const today = dateKey(now.getFullYear(),now.getMonth()+1,now.getDate());
      if (today !== lastDate) {
        lastDate = today;
        applySeason();
      }
    },60000);
  }

  window.MaksoftSeasonal = {
    refresh:applySeason,
    enabled:() => enabled,
    current:() => current
  };

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded",init,{once:true});
  } else {
    init();
  }
})();