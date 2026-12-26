/**
 * Backend for the IoT Fingerprint Visitor Attendance System.
 * Set the script property SPREADSHEET_ID in Project Settings.
 */
const SHEET_REGISTRATION = "Data Pendaftaran";
const SHEET_ATTENDANCE = "Data Absensi";
const SENSOR_ID_LIMIT = 127;
const TIME_ZONE = "Asia/Jakarta";

// Values stored in the sheet (kept in Indonesian to match existing data)
const STATUS = {
  PENDING: "Pendaftaran",
  ACTIVE: "Aktif",
  EXPIRED: "Batas Waktu",
  INACTIVE: "Tidak Aktif",
  DONE: "Selesai",
  FULL: "Sensor Penuh",
};
const IN_USE = [STATUS.PENDING, STATUS.ACTIVE, STATUS.EXPIRED];

// ---------- Web app ----------

function doGet(e) {
  if (e.parameter.action === "getSystemUpdate") return getSystemUpdate();
  return ContentService.createTextOutput("Web app is running.");
}

function doPost(e) {
  try {
    const { action, id } = JSON.parse(e.postData.contents);
    switch (action) {
      case "registerConfirm":
        return changeStatus(id, [STATUS.PENDING], STATUS.ACTIVE);
      case "deleteConfirm":
        return changeStatus(id, IN_USE, STATUS.INACTIVE);
      case "attendance":
        return recordAttendance(id);
      default:
        return json({ status: "error", message: "Unknown action" });
    }
  } catch (error) {
    console.error(error);
    return json({ status: "error", message: String(error) });
  }
}

// ---------- Handlers ----------

/** Returns visitors to enroll, the name cache, and IDs to delete from the sensor. */
function getSystemUpdate() {
  const { sheet, rows, col } = readSheet(SHEET_REGISTRATION);
  const register = [];
  const memory = [];
  const toDelete = [];
  const seen = new Set();

  // Newest rows first, so a recycled ID resolves to its latest owner
  for (let i = rows.length - 1; i > 0; i--) {
    const id = rows[i][col("ID")];
    if (!id) continue;
    const status = statusOf(rows[i], col);

    if (status === STATUS.INACTIVE) {
      toDelete.push(id);
      sheet.getRange(i + 1, col("Status") + 1).setValue(STATUS.DONE);
    } else if (IN_USE.includes(status) && !seen.has(String(id))) {
      const visitor = { id, name: rows[i][col("Nama Lengkap")] };
      memory.push(visitor);
      if (status === STATUS.PENDING) register.push(visitor);
      seen.add(String(id));
    }
  }

  return json({
    register: register.reverse(),
    memory: memory.reverse(),
    delete: toDelete,
  });
}

function changeStatus(id, allowed, newStatus) {
  const { sheet, rows, col } = readSheet(SHEET_REGISTRATION);
  const index = findVisitor(rows, col, id, allowed);
  if (index === -1)
    return json({ status: "error", message: `ID ${id} not found` });

  sheet.getRange(index + 1, col("Status") + 1).setValue(newStatus);
  return json({ status: "success" });
}

/** Checks a visitor out if there is an open entry today, otherwise checks them in. */
function recordAttendance(id) {
  const registration = readSheet(SHEET_REGISTRATION);
  const index = findVisitor(registration.rows, registration.col, id, IN_USE);
  if (index === -1)
    return json({ status: "error", message: `ID ${id} is not active` });

  const field = (name) => registration.rows[index][registration.col(name)];
  const name = field("Nama Lengkap");

  const { sheet, rows, col } = readSheet(SHEET_ATTENDANCE);
  const now = new Date();
  const today = formatDate(now);
  const time = Utilities.formatDate(now, TIME_ZONE, "HH:mm:ss");

  for (let i = rows.length - 1; i > 0; i--) {
    const row = rows[i];
    const isOpen =
      String(row[col("ID")]) === String(id) &&
      row[col("Nama Lengkap")] === name &&
      row[col("Tanggal")] &&
      formatDate(new Date(row[col("Tanggal")])) === today &&
      row[col("Pergi")] === "";

    if (isOpen) {
      sheet.getRange(i + 1, col("Pergi") + 1).setValue(time);
      return json({ status: "success", type: "checkout", time });
    }
  }

  sheet.appendRow([
    id,
    name,
    field("Lembaga Terkait"),
    field("Kepentingan"),
    now,
    time,
    "",
  ]);
  formatRow(sheet, sheet.getLastRow());
  return json({ status: "success", type: "checkin", time });
}

// ---------- Triggers ----------

/** Trigger: on form submit. Sets the end date and assigns a sensor ID. */
function onRegistrationSubmit() {
  const { sheet, rows, col } = readSheet(SHEET_REGISTRATION);
  const newRow = rows.length;
  const entry = rows[newRow - 1];
  const setCell = (name, value) =>
    sheet.getRange(newRow, col(name) + 1).setValue(value);

  const endDate = new Date(entry[col("Timestamp")]);
  endDate.setDate(
    endDate.getDate() + parseDurationDays(entry[col("Durasi Kunjungan")]),
  );
  setCell("Tanggal Selesai", endDate);
  setCell("Status", STATUS.PENDING);

  const id = nextSensorId(rows.slice(1, -1), col);
  if (id > SENSOR_ID_LIMIT) {
    setCell("Status", STATUS.FULL);
    return;
  }
  setCell("ID", id);
  formatRow(sheet, newRow);
}

/** Trigger: daily. Marks active visitors whose visit period has ended. */
function markExpiredVisitors() {
  const today = new Date();
  today.setHours(0, 0, 0, 0);
  updateByEndDate(STATUS.ACTIVE, STATUS.EXPIRED, today);
}

/** Trigger: daily. Deactivates visitors expired for more than one month. */
function deactivateExpiredVisitors() {
  const monthAgo = new Date();
  monthAgo.setMonth(monthAgo.getMonth() - 1);
  updateByEndDate(STATUS.EXPIRED, STATUS.INACTIVE, monthAgo);
}

// ---------- Helpers ----------

function readSheet(name) {
  const spreadsheetId =
    PropertiesService.getScriptProperties().getProperty("SPREADSHEET_ID");
  const sheet = SpreadsheetApp.openById(spreadsheetId).getSheetByName(name);
  const rows = sheet.getDataRange().getValues();
  const header = rows[0].map((cell) => String(cell).trim().toLowerCase());
  const col = (title) => header.indexOf(title.toLowerCase());
  return { sheet, rows, col };
}

/** Case-insensitive, because operators type some statuses by hand. */
function statusOf(row, col) {
  const text = String(row[col("Status")]).trim().toLowerCase();
  return (
    Object.values(STATUS).find((status) => status.toLowerCase() === text) || ""
  );
}

function findVisitor(rows, col, id, statuses) {
  for (let i = rows.length - 1; i > 0; i--) {
    const status = statusOf(rows[i], col);
    if (String(rows[i][col("ID")]) === String(id) && statuses.includes(status))
      return i;
  }
  return -1;
}

/** Reuses a finished ID when possible, otherwise returns the next new one. */
function nextSensorId(rows, col) {
  const inUse = new Set();
  const done = new Set();
  let highest = 0;

  rows.forEach((row) => {
    const id = Number(row[col("ID")]);
    if (!id) return;
    const status = statusOf(row, col);
    if (IN_USE.includes(status)) inUse.add(id);
    if (status === STATUS.DONE) done.add(id);
    highest = Math.max(highest, id);
  });

  const reusable = [...done].find((id) => !inUse.has(id));
  return reusable || highest + 1;
}

function updateByEndDate(from, to, before) {
  const { sheet, rows, col } = readSheet(SHEET_REGISTRATION);
  for (let i = 1; i < rows.length; i++) {
    const endDate = rows[i][col("Tanggal Selesai")];
    if (
      statusOf(rows[i], col) === from &&
      endDate &&
      new Date(endDate) < before
    ) {
      sheet.getRange(i + 1, col("Status") + 1).setValue(to);
    }
  }
}

/** Converts Indonesian durations such as "dua minggu" or "3 hari" into days. */
function parseDurationDays(text) {
  if (!text) return 0;
  const words = [
    "satu",
    "dua",
    "tiga",
    "empat",
    "lima",
    "enam",
    "tujuh",
    "delapan",
    "sembilan",
    "sepuluh",
  ];
  let value = String(text)
    .toLowerCase()
    .replace(/sehari/g, "1 hari")
    .replace(/seminggu/g, "1 minggu")
    .replace(/sebulan/g, "1 bulan");
  words.forEach((word, i) => (value = value.replaceAll(word, String(i + 1))));

  const unitDays = { hari: 1, minggu: 7, bulan: 30 };
  let total = 0;
  for (const [, amount, unit] of value.matchAll(
    /(\d+)\s*(hari|minggu|bulan)/g,
  )) {
    total += Number(amount) * unitDays[unit];
  }
  return total;
}

function formatDate(date) {
  return Utilities.formatDate(date, TIME_ZONE, "yyyy-MM-dd");
}

function formatRow(sheet, row) {
  sheet
    .getRange(row, 1, 1, sheet.getLastColumn())
    .setHorizontalAlignment("center")
    .setFontFamily("Times New Roman")
    .setFontSize(11);
}

function json(data) {
  return ContentService.createTextOutput(JSON.stringify(data)).setMimeType(
    ContentService.MimeType.JSON,
  );
}
