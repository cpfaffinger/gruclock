function humanFileSize(bytes) {
  if (bytes === 0) {
    return "0 B";
  }

  const k = 1024;
  const sizes = ["B", "KB", "MB"];
  const i = Math.floor(Math.log(bytes) / Math.log(k));

  return parseFloat((bytes / Math.pow(k, i)).toFixed(2)) + " " + sizes[i];
}

function apiFetch(url, options = {}) {
  const token = localStorage.getItem("Authorization");

  const fetchOptions = { ...options };

  if (!fetchOptions.headers) {
    fetchOptions.headers = {};
  } else {
    fetchOptions.headers = { ...fetchOptions.headers };
  }

  if (token) {
    fetchOptions.headers["Authorization"] = `Bearer ${token}`;
  }

  return fetch(url, fetchOptions);
}

function includeHTML(id, url, callback) {
  fetch(url)
    .then((response) => response.text())
    .then((data) => {
      document.getElementById(id).innerHTML = data;
      if (typeof callback === "function") callback();
    });
}

function setHeaderTitle(title) {
  const interval = setInterval(() => {
    const h1 = document.getElementById("header-title");
    if (h1) {
      h1.textContent = title;
      clearInterval(interval);
    }
  }, 20);
}

document.addEventListener("DOMContentLoaded", () => {
  if (document.getElementById("header-placeholder")) {
    includeHTML("header-placeholder", "./header.html?v=3", () => {
      let pageTitle =
        document.title && document.title.trim()
          ? document.title.trim()
          : "Placeholder Title";
      setHeaderTitle(pageTitle);
    });
  }
  if (document.getElementById("footer-placeholder")) {
    includeHTML("footer-placeholder", "./footer.html?v=3");
  }
});

// GruClock: background polling (mirror, live state) must not load the device during an upload.
// An upload started in any tab sets "gruUploadActive" (timestamp); polling pauses for up to 3 minutes,
// and also while the tab is hidden.
const GRU_UPLOAD_PAUSE_MS = 180000;

function gruMarkUpload(active) {
  try {
    if (active) localStorage.setItem("gruUploadActive", String(Date.now()));
    else localStorage.removeItem("gruUploadActive");
  } catch (e) {
    // storage unavailable: polling just keeps running
  }
}

function gruPollingAllowed() {
  if (document.hidden) return false;
  try {
    const t = parseInt(localStorage.getItem("gruUploadActive") || "0", 10);
    if (t && Date.now() - t < GRU_UPLOAD_PAUSE_MS) return false;
  } catch (e) {
    // ignore
  }
  return true;
}
