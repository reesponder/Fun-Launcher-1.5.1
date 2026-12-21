CREATE TABLE garage_parking (
    vehicle TEXT PRIMARY KEY REFERENCES vehicle_records(asset) ON DELETE CASCADE,
    garage TEXT NOT NULL UNIQUE REFERENCES ownership(id) ON DELETE RESTRICT,
    parked_utc TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);

PRAGMA user_version=8;
