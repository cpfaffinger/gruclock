// GruClock: clock pages, time zone / NTP and "Neue Lage" countdown settings
const GRU_TIMEZONES = [
  { name: "Europe/Vienna", posix: "CET-1CEST,M3.5.0,M10.5.0/3" },
  { name: "Europe/Berlin", posix: "CET-1CEST,M3.5.0,M10.5.0/3" },
  { name: "Europe/Zurich", posix: "CET-1CEST,M3.5.0,M10.5.0/3" },
  { name: "Europe/Paris", posix: "CET-1CEST,M3.5.0,M10.5.0/3" },
  { name: "Europe/Rome", posix: "CET-1CEST,M3.5.0,M10.5.0/3" },
  { name: "Europe/London", posix: "GMT0BST,M3.5.0/1,M10.5.0" },
  { name: "Europe/Lisbon", posix: "WET0WEST,M3.5.0/1,M10.5.0" },
  { name: "Europe/Helsinki", posix: "EET-2EEST,M3.5.0/3,M10.5.0/4" },
  { name: "Europe/Istanbul", posix: "<+03>-3" },
  { name: "UTC", posix: "UTC0" },
  { name: "America/New_York", posix: "EST5EDT,M3.2.0,M11.1.0" },
  { name: "America/Los_Angeles", posix: "PST8PDT,M3.2.0,M11.1.0" },
  { name: "Asia/Tokyo", posix: "JST-9" },
  { name: "Australia/Sydney", posix: "AEST-10AEDT,M10.1.0,M4.1.0/3" },
];

function clockHandler() {
  return {
    timezones: GRU_TIMEZONES,
    cfg: {
      tz_name: "Europe/Vienna",
      timezone: "CET-1CEST,M3.5.0,M10.5.0/3",
      ntp_server: "at.pool.ntp.org",
      ntp_server2: "pool.ntp.org",
      page_seconds: 10,
      pages: 7,
      countdown_target: "",
      countdown_title: "Neue Lage",
      page_durations: [10, 10, 10],
      clock_show_seconds: true,
      clock_blink_colon: false,
      clock_seconds_bar: true,
      color_rotate_seconds: 60,
      colors: [
        { mode: 0, color: "#FFFFFF" },
        { mode: 0, color: "#FFFFFF" },
        { mode: 0, color: "#FFFFFF" },
      ],
    },
    pageLabels: ["Uhrzeit", "Datum", "Neue Lage"],
    colorModes: [
      { value: 0, label: "Feste Farbe" },
      { value: 1, label: "Verlauf über die Sekunden (0–59)" },
      { value: 2, label: "Rotierend" },
    ],
    tzChoice: "Europe/Vienna",
    pageClock: true,
    pageDate: true,
    pageCountdown: true,
    state: null,
    statusMsg: "",
    saving: false,
    timer: null,

    async init() {
      await this.load();
      await this.refreshState();
      this.pollLoop();
    },

    async load() {
      try {
        const res = await apiFetch("/api/v1/clock/config");
        if (!res.ok) {
          this.statusMsg = "Laden fehlgeschlagen (" + res.status + ")";
          return;
        }
        const j = await res.json();
        this.cfg = { ...this.cfg, ...j };
        const known = this.timezones.find((t) => t.name === this.cfg.tz_name);
        this.tzChoice = known ? known.name : "custom";
        this.pageClock = (this.cfg.pages & 1) !== 0;
        this.pageDate = (this.cfg.pages & 2) !== 0;
        this.pageCountdown = (this.cfg.pages & 4) !== 0;
      } catch (e) {
        this.statusMsg = "Laden fehlgeschlagen";
      }
    },

    onTzChange() {
      const t = this.timezones.find((z) => z.name === this.tzChoice);
      if (t) {
        this.cfg.tz_name = t.name;
        this.cfg.timezone = t.posix;
      } else {
        this.cfg.tz_name = "custom";
      }
    },

    async save() {
      const pages =
        (this.pageClock ? 1 : 0) | (this.pageDate ? 2 : 0) | (this.pageCountdown ? 4 : 0);
      if (pages === 0) {
        this.statusMsg = "Mindestens eine Seite muss aktiv sein.";
        return;
      }
      this.saving = true;
      this.statusMsg = "Speichere...";
      const body = {
        tz_name: this.cfg.tz_name,
        timezone: this.cfg.timezone,
        ntp_server: this.cfg.ntp_server,
        ntp_server2: this.cfg.ntp_server2,
        page_durations: this.cfg.page_durations.map((v) => parseInt(v, 10)),
        clock_show_seconds: !!this.cfg.clock_show_seconds,
        clock_blink_colon: !!this.cfg.clock_blink_colon,
        clock_seconds_bar: !!this.cfg.clock_seconds_bar,
        color_rotate_seconds: parseInt(this.cfg.color_rotate_seconds, 10),
        colors: this.cfg.colors.map((c) => ({ mode: parseInt(c.mode, 10), color: c.color.toUpperCase() })),
        pages,
        countdown_target: this.cfg.countdown_target || "",
        countdown_title: this.cfg.countdown_title,
      };
      try {
        const res = await apiFetch("/api/v1/clock/config", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(body),
        });
        const j = await res.json();
        if (res.ok) {
          this.statusMsg = "Gespeichert.";
          this.cfg = { ...this.cfg, ...j };
          await this.refreshState();
        } else {
          this.statusMsg = "Fehler: " + (j.message || res.status);
        }
      } catch (e) {
        this.statusMsg = "Speichern fehlgeschlagen";
      }
      this.saving = false;
    },

    clearTarget() {
      this.cfg.countdown_target = "";
    },

    async showPage(page) {
      try {
        await apiFetch("/api/v1/clock/page", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ page }),
        });
        await this.refreshState();
      } catch (e) {
        // ignore
      }
    },

    // one request at a time; slower after failures; paused while hidden or while an upload runs
    pollFails: 0,
    inFlight: false,

    async pollLoop() {
      if (gruPollingAllowed()) {
        const ok = await this.refreshState();
        this.pollFails = ok ? 0 : Math.min(this.pollFails + 1, 6);
      }
      const delay = this.pollFails ? 1000 * 2 ** this.pollFails : 1000;
      this.timer = setTimeout(() => this.pollLoop(), delay);
    },

    async refreshState() {
      if (this.inFlight) return true;
      this.inFlight = true;
      try {
        const res = await apiFetch("/api/v1/clock/state");
        if (res.ok) {
          this.state = await res.json();
          return true;
        }
        return false;
      } catch (e) {
        return false; // device busy / rebooting
      } finally {
        this.inFlight = false;
      }
    },

    fmt(n) {
      return typeof n === "number" ? n.toLocaleString("de-DE") : "-";
    },

    pageName(p) {
      return ["Uhrzeit", "Datum", "Neue Lage"][p] || "?";
    },
  };
}
