const compareForm = document.querySelector("#compare-form");
const candidateInput = document.querySelector("#candidate-path");
const keeperInput = document.querySelector("#keeper-path");
const compareButton = document.querySelector("#compare-button");
const notice = document.querySelector("#notice");
const changesTable = document.querySelector("#changes");
const changeFilter = document.querySelector("#change-filter");
const pathSearch = document.querySelector("#path-search");

let comparisonResult = null;

function setNotice(message, isError = false) {
  notice.textContent = message;
  notice.classList.toggle("error", isError);
}

async function requestJson(url, body) {
  const response = await fetch(url, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });
  const result = await response.json();
  if (!response.ok) {
    throw new Error(result.error || `Request failed (${response.status})`);
  }
  return result;
}

function formatSize(size) {
  if (size === null || size === undefined) {
    return "—";
  }
  if (size < 1024) {
    return `${size} B`;
  }
  const units = ["KB", "MB", "GB", "TB"];
  let value = size / 1024;
  let unit = units[0];
  for (let index = 1; value >= 1024 && index < units.length; index += 1) {
    value /= 1024;
    unit = units[index];
  }
  return `${value.toFixed(1)} ${unit}`;
}

function formatIndexTime(seconds) {
  if (seconds === null || seconds === undefined) {
    return "unknown";
  }
  return new Date(seconds * 1000).toLocaleString(undefined, {
    dateStyle: "medium",
    timeStyle: "short",
  });
}

function makeChangeBadge(kind) {
  const badge = document.createElement("span");
  badge.className = `change-badge ${kind}`;
  const labels = {
    added: "＋ ADDED",
    removed: "− REMOVED",
    modified: "✎ MODIFIED",
    unchanged: "＝ SAME",
  };
  badge.textContent = labels[kind];
  return badge;
}

function clearComparison() {
  comparisonResult = null;
  document.querySelector("#index-warning").hidden = true;
  document.querySelector("#candidate-count").textContent = "—";
  document.querySelector("#keeper-count").textContent = "—";
  document.querySelector("#unchanged-count").textContent = "—";
  const status = document.querySelector("#subset-status");
  status.textContent = "—";
  status.classList.remove("status-subset", "status-not-subset");
  const badge = document.querySelector("#pair-badge");
  badge.textContent = "No indexes compared";
  badge.removeAttribute("title");
  badge.className = "badge neutral";
  document.querySelector("#change-summary").replaceChildren();
  changesTable.replaceChildren();
  const row = document.createElement("tr");
  const cell = document.createElement("td");
  cell.colSpan = 4;
  cell.className = "empty-cell";
  cell.textContent = "Compare two file indexes to see changes.";
  row.append(cell);
  changesTable.append(row);
}

function renderComparison() {
  if (!comparisonResult) {
    return;
  }

  const result = comparisonResult;
  document.querySelector("#candidate-index-time").textContent =
    formatIndexTime(result.candidateIndexTime);
  document.querySelector("#keeper-index-time").textContent =
    formatIndexTime(result.keeperIndexTime);
  document.querySelector("#index-warning").hidden = false;
  document.querySelector("#candidate-count").textContent =
    result.candidateFileCount.toLocaleString();
  document.querySelector("#keeper-count").textContent =
    result.keeperFileCount.toLocaleString();
  document.querySelector("#unchanged-count").textContent =
    result.summary.unchanged.toLocaleString();

  const status = document.querySelector("#subset-status");
  status.textContent = result.candidateIsStrictContentSubset
    ? "Strict subset"
    : "Not a strict subset";
  status.classList.toggle("status-subset", result.candidateIsStrictContentSubset);
  status.classList.toggle("status-not-subset", !result.candidateIsStrictContentSubset);

  const badge = document.querySelector("#pair-badge");
  badge.textContent = `${candidateInput.value.trim()} → ${keeperInput.value.trim()}`;
  badge.title = badge.textContent;
  badge.className = `badge ${result.candidateIsStrictContentSubset ? "subset" : "neutral"}`;

  const summary = document.querySelector("#change-summary");
  summary.replaceChildren();
  for (const [kind, label, symbol] of [
    ["added", "added", "＋"],
    ["removed", "removed", "−"],
    ["modified", "modified", "✎"],
    ["unchanged", "unchanged", "＝"],
  ]) {
    const pill = document.createElement("span");
    pill.className = `change-pill ${kind}`;
    pill.textContent = `${symbol} ${result.summary[kind]} ${label}`;
    summary.append(pill);
  }

  const filter = changeFilter.value;
  const query = pathSearch.value.trim().toLocaleLowerCase();
  const visibleChanges = result.changes.filter((change) =>
    (filter === "all" || change.kind === filter) &&
    change.path.toLocaleLowerCase().includes(query));

  changesTable.replaceChildren();
  if (visibleChanges.length === 0) {
    const row = document.createElement("tr");
    const cell = document.createElement("td");
    cell.colSpan = 4;
    cell.className = "empty-cell";
    cell.textContent = "No files match this filter.";
    row.append(cell);
    changesTable.append(row);
    return;
  }

  for (const change of visibleChanges) {
    const row = document.createElement("tr");
    row.className = `change-${change.kind}`;
    const statusCell = document.createElement("td");
    statusCell.append(makeChangeBadge(change.kind));
    const pathCell = document.createElement("td");
    pathCell.className = "file-path";
    pathCell.textContent = change.path;
    const candidateCell = document.createElement("td");
    candidateCell.textContent = formatSize(change.candidateSize);
    const keeperCell = document.createElement("td");
    keeperCell.textContent = formatSize(change.keeperSize);
    row.append(statusCell, pathCell, candidateCell, keeperCell);
    changesTable.append(row);
  }
}

compareForm.addEventListener("submit", async (event) => {
  event.preventDefault();
  const candidate = candidateInput.value.trim();
  const keeper = keeperInput.value.trim();
  if (!candidate || !keeper) {
    setNotice("Enter both index directories.", true);
    return;
  }

  compareButton.disabled = true;
  clearComparison();
  setNotice("Comparing saved index hashes without scanning source files…");
  try {
    comparisonResult = await requestJson("/api/compare", { candidate, keeper });
    renderComparison();
    setNotice(
      comparisonResult.candidateIsStrictContentSubset
        ? "Candidate content is a strict subset of keeper content."
        : "Candidate content is not a strict subset of keeper content.",
    );
  } catch (error) {
    comparisonResult = null;
    setNotice(error.message, true);
  } finally {
    compareButton.disabled = false;
  }
});

changeFilter.addEventListener("change", renderComparison);
pathSearch.addEventListener("input", renderComparison);
