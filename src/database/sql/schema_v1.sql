CREATE TABLE cabinets (
    id TEXT NOT NULL PRIMARY KEY,
    name TEXT NOT NULL,
    location TEXT NOT NULL,
    last_seen_at TEXT
);

CREATE TABLE lockers (
    id TEXT NOT NULL PRIMARY KEY,
    cabinet_id TEXT NOT NULL REFERENCES cabinets(id),
    size TEXT NOT NULL CHECK (size IN ('S', 'M', 'L')),
    last_door TEXT NOT NULL DEFAULT 'UNKNOWN' CHECK (last_door IN ('UNKNOWN', 'CLOSED', 'OPEN')),
    last_occupancy TEXT NOT NULL DEFAULT 'UNKNOWN' CHECK (last_occupancy IN ('UNKNOWN', 'EMPTY', 'OCCUPIED')),
    last_health TEXT NOT NULL DEFAULT 'UNKNOWN' CHECK (last_health IN ('UNKNOWN', 'NORMAL', 'FAULT')),
    updated_at TEXT
);

CREATE TABLE parcels (
    id TEXT NOT NULL PRIMARY KEY,
    locker_id TEXT NOT NULL REFERENCES lockers(id),
    status TEXT NOT NULL CHECK (status IN (
        'PENDING_DEPOSIT', 'STORED', 'PENDING_PICKUP', 'PICKED_UP', 'RECONCILE_REQUIRED', 'CANCELLED'
    )),
    code_hash BLOB,
    code_salt BLOB,
    code_expires_at TEXT,
    deposited_at TEXT,
    picked_at TEXT,
    created_at TEXT NOT NULL
);

CREATE TABLE operations (
    id TEXT NOT NULL PRIMARY KEY,
    parcel_id TEXT REFERENCES parcels(id),
    locker_id TEXT NOT NULL REFERENCES lockers(id),
    kind TEXT NOT NULL,
    status TEXT NOT NULL CHECK (status IN (
        'RESERVED', 'SENT', 'ACKED', 'WAIT_CLOSE', 'SUCCEEDED', 'FAILED', 'UNCERTAIN'
    )),
    session_id TEXT,
    deadline_at TEXT,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    error TEXT
);

CREATE TABLE command_records (
    request_id TEXT NOT NULL PRIMARY KEY,
    operation_id TEXT REFERENCES operations(id),
    action TEXT NOT NULL,
    cabinet_id TEXT NOT NULL REFERENCES cabinets(id),
    locker_id TEXT REFERENCES lockers(id),
    session_id TEXT,
    status TEXT NOT NULL,
    sent_at TEXT,
    ack_at TEXT,
    error TEXT
);

CREATE TABLE alarms (
    id TEXT NOT NULL PRIMARY KEY,
    cabinet_id TEXT NOT NULL REFERENCES cabinets(id),
    locker_id TEXT REFERENCES lockers(id),
    code TEXT NOT NULL,
    severity TEXT NOT NULL,
    status TEXT NOT NULL,
    first_at TEXT NOT NULL,
    last_at TEXT NOT NULL,
    confirmed_at TEXT,
    resolved_at TEXT,
    note TEXT
);

CREATE TABLE operation_logs (
    id INTEGER PRIMARY KEY,
    operation_id TEXT REFERENCES operations(id),
    cabinet_id TEXT NOT NULL REFERENCES cabinets(id),
    locker_id TEXT REFERENCES lockers(id),
    action TEXT NOT NULL,
    result TEXT NOT NULL,
    created_at TEXT NOT NULL,
    detail TEXT
);

CREATE UNIQUE INDEX one_active_parcel_per_locker ON parcels(locker_id)
WHERE status IN ('PENDING_DEPOSIT', 'STORED', 'PENDING_PICKUP', 'RECONCILE_REQUIRED');

CREATE UNIQUE INDEX one_active_operation_per_locker ON operations(locker_id)
WHERE status IN ('RESERVED', 'SENT', 'ACKED', 'WAIT_CLOSE', 'UNCERTAIN');
