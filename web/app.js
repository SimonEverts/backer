const scanForm = document.querySelector("#scan-form");
const rootInput = document.querySelector("#backup-root");
const scanButton = document.querySelector("#scan-button");
const notice = document.querySelector("#notice");
const subsetPairs = document.querySelector("#subset-pairs");
const pairsCaption = document.querySelector("#pairs-caption");
const candidateSelect = document.querySelector("#candidate-select");
const keeperSelect = document.querySelector("#keeper-select");
const compareButton = document.querySelector("#compare-button");
const changesTable = document.querySelector("#changes");
const changeFilter = document.querySelector("#change-filter");
const pathSearch = document.querySelector("#path-search");

let scanResult = null;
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

function makeOption(snapshot, index) {
  const option = document.createElement("option");
  option.value = String(index);
  option.textContent = `${snapshot.name} · ${snapshot.fileCount.toLocaleString()} files`;
  return option;
}

function renderSnapshots() {
  candidateSelect.replaceChildren();
  keeperSelect.replaceChildren();
  if (!scanResult) {
    candidateSelect.disabled = true;
    keeperSelect.disabled = true;
    compareButton.disabled = true;
    return;
  }

  scanResult.snapshots.forEach((snapshot, index) => {
    candidateSelect.append(makeOption(snapshot, index));
    keeperSelect.append(makeOption(snapshot, index));
  });
  candidateSelect.disabled = scanResult.snapshots.length < 1;
  keeperSelect.disabled = scanResult.snapshots.length < 2;
  compareButton.disabled = scanResult.snapshots.length < 2;
  if (scanResult.snapshots.length > 1) {
    keeperSelect.selectedIndex = 1;
  }
}

function renderPairs() {
  subsetPairs.replaceChildren();
  const pairs = scanResult?.subsetPairs ?? [];
  document.querySelector("#subset-count").textContent = String(pairs.length);
  pairsCaption.textContent = `${pairs.length} found`;

  if (!scanResult) {
    subsetPairs.innerHTML = '<div class="empty-state">Subset pairs will appear here.</div>';
    return;
  }
  if (pairs.length === 0) {
    subsetPairs.innerHTML = '<div class="empty-state">No strict subset pairs found.</div>';
    return;
  }

  for (const [pairIndex, pair] of pairs.entries()) {
    const candidate = scanResult.snapshots[pair.candidate];
    const keeper = scanResult.snapshots[pair.keeper];
    const button = document.createElement("button");
    button.type = "button";
    button.className = "pair-item";
    button.dataset.pairIndex = String(pairIndex);

    const title = document.createElement("span");
    title.className = "pair-title";
    title.textContent = `${candidate.name} → ${keeper.name}`;
    const description = document.createElement("span");
    description.className = "pair-description";
    description.textContent = `${candidate.fileCount.toLocaleString()} → ${keeper.fileCount.toLocaleString()} files · strict subset`;
    button.append(title, description);
    button.addEventListener("click", () => {
      candidateSelect.value = String(pair.candidate);
      keeperSelect.value = String(pair.keeper);
      compareSelected();
    });
    subsetPairs.append(button);
  }
}

function clearComparison() {
  comparisonResult = null;
  document.querySelector("#file-count").textContent = "—";
  const status = document.querySelector("#subset-status");
  status.textContent = "—";
  status.classList.remove("status-subset", "status-not-subset");
  const badge = document.querySelector("#pair-badge");
  badge.textContent = "No pair selected";
  badge.className = "badge neutral";
  document.querySelector("#change-summary").replaceChildren();
  changesTable.replaceChildren();
  const row = document.createElement("tr");
  const cell = document.createElement("td");
  cell.colSpan = 4;
  cell.className = "empty-cell";
  cell.textContent = "Select a subset pair or compare two snapshots.";
  row.append(cell);
  changesTable.append(row);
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

function renderComparison() {
  if (!comparisonResult) {
    return;
  }

  const result = comparisonResult;
  document.querySelector("#file-count").textContent =
    `${result.candidate.fileCount.toLocaleString()} ↔ ${result.keeper.fileCount.toLocaleString()}`;
  const status = document.querySelector("#subset-status");
  status.textContent = result.candidateIsStrictSubset ? "Strict subset" : "Not a strict subset";
  status.classList.toggle("status-subset", result.candidateIsStrictSubset);
  status.classList.toggle("status-not-subset", !result.candidateIsStrictSubset);

  const badge = document.querySelector("#pair-badge");
  badge.textContent = `${result.candidate.name} → ${result.keeper.name}`;
  badge.className = `badge ${result.candidateIsStrictSubset ? "subset" : "neutral"}`;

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

async function compareSelected() {
  if (!scanResult) {
    return;
  }
  const candidate = scanResult.snapshots[Number(candidateSelect.value)];
  const keeper = scanResult.snapshots[Number(keeperSelect.value)];
  if (!candidate || !keeper) {
    setNotice("Choose a candidate and a keeper snapshot.", true);
    return;
  }

  compareButton.disabled = true;
  setNotice(`Comparing ${candidate.name} with ${keeper.name}…`);
  try {
    comparisonResult = await requestJson("/api/compare", {
      candidate: candidate.path,
      keeper: keeper.path,
    });
    renderComparison();
    setNotice(
      comparisonResult.candidateIsStrictSubset
        ? `${candidate.name} is a strict subset of ${keeper.name}.`
        : `${candidate.name} is not a strict subset of ${keeper.name}.`,
    );
  } catch (error) {
    setNotice(error.message, true);
  } finally {
    compareButton.disabled = scanResult.snapshots.length < 2;
  }
}

scanForm.addEventListener("submit", async (event) => {
  event.preventDefault();
  const root = rootInput.value.trim();
  if (!root) {
    setNotice("Enter a folder containing backup directories.", true);
    return;
  }

  scanButton.disabled = true;
  clearComparison();
  scanResult = null;
  renderSnapshots();
  renderPairs();
  setNotice("Scanning backups and computing file hashes…");
  try {
    scanResult = await requestJson("/api/scan", { root });
    document.querySelector("#snapshot-count").textContent = String(scanResult.snapshots.length);
    renderSnapshots();
    renderPairs();
    if (scanResult.snapshots.length < 2) {
      setNotice("At least two backup directories are needed to compare snapshots.", true);
    } else if (scanResult.subsetPairs.length > 0) {
      const [candidate, keeper] = scanResult.subsetPairs[0];
      candidateSelect.value = String(candidate);
      keeperSelect.value = String(keeper);
      await compareSelected();
    } else {
      setNotice("No strict subset pairs found. Select any two snapshots to inspect their changes.");
    }
  } catch (error) {
    document.querySelector("#snapshot-count").textContent = "—";
    document.querySelector("#subset-count").textContent = "—";
    setNotice(error.message, true);
  } finally {
    scanButton.disabled = false;
  }
});

compareButton.addEventListener("click", compareSelected);
changeFilter.addEventListener("change", renderComparison);
pathSearch.addEventListener("input", renderComparison);
