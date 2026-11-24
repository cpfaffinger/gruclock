// GruClock: optional API token protection (off by default)
function authHandler() {
  return {
    enabled: false,
    tokenSet: false,
    msg: "",
    busy: false,

    async init() {
      await this.load();
    },

    async load() {
      try {
        const res = await fetch("/api/v1/auth");
        const j = await res.json();
        this.enabled = !!j.enabled;
        this.tokenSet = !!j.token_set;
      } catch (e) {
        this.msg = "Status konnte nicht geladen werden";
      }
    },

    async setEnabled(on) {
      if (on && !localStorage.getItem("Authorization")) {
        this.msg = "Erst unten einen Token eintragen und speichern (er wird zum Einschalten mitgeschickt).";
        return;
      }
      this.busy = true;
      this.msg = on ? "Schalte Schutz ein..." : "Schalte Schutz aus...";
      try {
        const res = await apiFetch("/api/v1/auth", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ enabled: on }),
        });
        const j = await res.json();
        if (res.ok) {
          this.enabled = !!j.enabled;
          this.tokenSet = !!j.token_set;
          this.msg = this.enabled ? "Token-Schutz ist aktiv." : "Token-Schutz ist aus.";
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
