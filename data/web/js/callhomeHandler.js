// GruClock: call-home portal settings
function callhomeHandler() {
  return {
    url: "",
    status: {},
    msg: "",
    busy: false,
    timer: null,

    async init() {
      await this.load(true);
      this.timer = setInterval(() => {
        if (gruPollingAllowed()) this.load(false);
      }, 5000);
    },

    async load(setUrl) {
      try {
        const res = await apiFetch("/api/v1/callhome");
        if (!res.ok) {
          this.msg = "Status konnte nicht geladen werden (" + res.status + ")";
          return;
        }
        this.status = await res.json();
        if (setUrl) this.url = this.status.url || "";
      } catch (e) {
        this.msg = "Status konnte nicht geladen werden";
      }
    },

    async save() {
      this.busy = true;
      this.msg = "Speichere...";
      try {
        const res = await apiFetch("/api/v1/callhome", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ url: this.url.trim() }),
        });
        const j = await res.json();
        if (res.ok) {
          this.status = j;
          this.url = j.url || "";
          this.msg = j.enabled ? "Gespeichert. Die Uhr meldet sich in wenigen Sekunden." : "Call-Home ist aus.";
        } else {
          this.msg = "Fehler: " + (j.message || res.status);
        }
      } catch (e) {
        this.msg = "Anfrage fehlgeschlagen";
      }
      this.busy = false;
    },
  };
}
