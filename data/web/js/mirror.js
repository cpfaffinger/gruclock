// GruClock: display mirror. Renders /api/v1/display/frame (the elements the firmware drew) on a canvas,
// pixel-exact for text (same 5x7 font) and 7-segment digits.
function gruColor(c565) {
  const r = (c565 >> 11) & 0x1f;
  const g = (c565 >> 5) & 0x3f;
  const b = c565 & 0x1f;
  return `rgb(${(r << 3) | (r >> 2)},${(g << 2) | (g >> 4)},${(b << 3) | (b >> 2)})`;
}

function gruRoundRect(ctx, x, y, w, h, r, color) {
  if (w <= 0 || h <= 0) return;
  ctx.fillStyle = color;
  ctx.beginPath();
  if (r > 0 && ctx.roundRect) {
    ctx.roundRect(x, y, w, h, Math.min(r, w / 2, h / 2));
  } else {
    ctx.rect(x, y, w, h);
  }
  ctx.fill();
}

const GRU_SEGMENTS = [0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f];

function gruDigit(ctx, x, y, w, h, t, digit, c565) {
  if (digit < 0 || digit > 9) return;
  const len = Math.trunc((h - 3 * t) / 2);
  const rects = [
    [x + t, y, w - 2 * t, t],
    [x + w - t, y + t, t, len],
    [x + w - t, y + 2 * t + len, t, len],
    [x + t, y + 2 * t + 2 * len, w - 2 * t, t],
    [x, y + 2 * t + len, t, len],
    [x, y + t, t, len],
    [x + t, y + t + len, w - 2 * t, t],
  ];
  const mask = GRU_SEGMENTS[digit];
  const r = Math.trunc(t / 3);
  rects.forEach((s, i) => {
    if ((mask >> i) & 1) gruRoundRect(ctx, s[0], s[1], s[2], s[3], r, gruColor(c565));
  });
}

function gruText(ctx, x, y, size, c565, bytes) {
  const color = gruColor(c565);
  bytes.forEach((ch, i) => {
    const cx = x + i * 6 * size;
    ctx.fillStyle = "#000";
    ctx.fillRect(cx, y, 6 * size, 8 * size);
    ctx.fillStyle = color;
    for (let col = 0; col < 5; col++) {
      const line = GRU_FONT[ch * 5 + col];
      for (let row = 0; row < 8; row++) {
        if ((line >> row) & 1) ctx.fillRect(cx + col * size, y + row * size, size, size);
      }
    }
  });
}

function gruRenderFrame(canvas, frame) {
  const ctx = canvas.getContext("2d");
  ctx.setTransform(1, 0, 0, 1, 0, 0);
  ctx.fillStyle = "#000";
  ctx.fillRect(0, 0, 240, 240);
  if (!frame || frame.screen === "other") {
    gruText(ctx, 30, 104, 2, 0x8410, Array.from("Startbild /").map((c) => c.charCodeAt(0)));
    gruText(ctx, 30, 124, 2, 0x8410, Array.from("GIF / Meldung").map((c) => c.charCodeAt(0)));
    return;
  }
  for (const el of frame.els || []) {
    if (el[0] === "r") gruRoundRect(ctx, el[1], el[2], el[3], el[4], el[5], gruColor(el[6]));
    else if (el[0] === "d") gruDigit(ctx, el[1], el[2], el[3], el[4], el[5], el[6], el[7]);
    else if (el[0] === "t") gruText(ctx, el[1], el[2], el[3], el[4], el[5]);
  }
}

function mirrorHandler() {
  return {
    frame: null,
    ok: true,
    paused: false,
    timer: null,

    init() {
      this.tick();
    },

    async tick() {
      if (!this.paused && gruPollingAllowed()) {
        try {
          const res = await apiFetch("/api/v1/display/frame");
          if (res.ok) {
            this.frame = await res.json();
            this.ok = true;
            gruRenderFrame(this.$refs.canvas, this.frame);
          } else {
            this.ok = false;
          }
        } catch (e) {
          this.ok = false;
        }
      }
      // back off while the device does not answer (e.g. during an update) instead of piling up requests
      this.fails = this.ok ? 0 : Math.min((this.fails || 0) + 1, 6);
      const delay = !this.ok ? 1000 * 2 ** this.fails : this.frame && this.frame.party ? 300 : 1000;
      this.timer = setTimeout(() => this.tick(), delay);
    },
  };
}
