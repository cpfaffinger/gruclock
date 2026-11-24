// GruClock: saved Wi-Fi networks in priority order (top = tried first)
function wifiListHandler() {
  return {
    networks: [], // { ssid, has_password, password (only when changed) }
    max: 5,
    connectedSsid: "",
    newSsid: "",
    newPassword: "",
    showPw: false,
    msg: "",
    dirty: false,
    saving: false,

    async init() {
      await this.load();
      window.addEventListener("gru-use-ssid", (e) => {
        this.newSsid = e.detail || "";
        this.newPassword = "";
        const el = document.getElementById("new-ssid-pw");
        if (el) el.focus();
      });
    },

    async load() {
      try {
        const res = await apiFetch("/api/v1/wifi/networks");
        if (!res.ok) {
          this.msg = "Laden fehlgeschlagen (" + res.status + ")";
          return;
        }
        const j = await res.json();
        this.networks = (j.networks || []).map((n) => ({ ...n }));
        this.max = j.max || 5;
        this.connectedSsid = j.connected ? j.connected_ssid : "";
        this.dirty = false;
      } catch (e) {
        this.msg = "Laden fehlgeschlagen";
      }
    },

    move(i, d) {
      const j = i + d;
      if (j < 0 || j >= this.networks.length) return;
      const tmp = this.networks[i];
      this.networks[i] = this.networks[j];
      this.networks[j] = tmp;
      this.networks = [...this.networks];
      this.dirty = true;
    },

    remove(i) {
      this.networks.splice(i, 1);
      this.networks = [...this.networks];
      this.dirty = true;
    },

    add() {
      const ssid = this.newSsid.trim();
      const pw = this.newPassword;
      if (!ssid) {
        this.msg = "SSID fehlt.";
        return;
      }
      if (pw.length > 0 && (pw.length < 8 || pw.length > 63)) {
        this.msg = "Passwort: leer (offenes Netz) oder 8–63 Zeichen.";
        return;
      }
      const existing = this.networks.find((n) => n.ssid === ssid);
      if (existing) {
        if (pw.length === 0) {
          this.msg = "Passwort leer: das gespeicherte Passwort von " + ssid + " bleibt unverändert.";
          return;
        }
        existing.password = pw;
        existing.has_password = true;
      } else {
        if (this.networks.length >= this.max) {
          this.msg = "Maximal " + this.max + " Netzwerke.";
          return;
        }
        this.networks.push({ ssid, password: pw, has_password: pw.length > 0 });
      }
      this.networks = [...this.networks];
      this.newSsid = "";
      this.newPassword = "";
      this.dirty = true;
      this.msg = "Noch nicht gespeichert – „Liste speichern“ klicken.";
    },

    async save() {
      this.saving = true;
      this.msg = "Speichere...";
      const body = {
        networks: this.networks.map((n) =>
          n.password !== undefined ? { ssid: n.ssid, password: n.password } : { ssid: n.ssid },
        ),
      };
      try {
        const res = await apiFetch("/api/v1/wifi/networks", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify(body),
        });
        const j = await res.json();
        if (res.ok) {
          this.networks = (j.networks || []).map((n) => ({ ...n }));
          this.dirty = false;
          this.msg = "Gespeichert. Wird beim nächsten Verbindungsaufbau verwendet.";
        } else {
          this.msg = "Fehler: " + (j.message || res.status);
        }
      } catch (e) {
        this.msg = "Speichern fehlgeschlagen";
      }
      this.saving = false;
    },
  };
}
