CREATE TABLE purchase_vehicle_snapshots (
    purchase TEXT PRIMARY KEY REFERENCES purchases(id) ON DELETE CASCADE,
    model TEXT NOT NULL CHECK (length(model)=16),
    x REAL NOT NULL, y REAL NOT NULL, z REAL NOT NULL, heading REAL NOT NULL,
    body REAL, engine REAL, tank REAL, dirt REAL, cabin REAL,
    locked INTEGER NOT NULL CHECK (locked IN (0,1))
);

PRAGMA user_version = 4;
