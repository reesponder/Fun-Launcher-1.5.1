CREATE TABLE vehicle_records (
    asset TEXT PRIMARY KEY REFERENCES ownership(id) ON DELETE CASCADE,
    model TEXT NOT NULL CHECK (length(model)=16),
    x REAL NOT NULL, y REAL NOT NULL, z REAL NOT NULL, heading REAL NOT NULL,
    body REAL, engine REAL, tank REAL, dirt REAL, cabin REAL,
    locked INTEGER NOT NULL DEFAULT 0 CHECK (locked IN (0,1)),
    status INTEGER NOT NULL CHECK (status IN (1,2,3)),
    observed_utc TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE social_contacts (
    id TEXT NOT NULL UNIQUE,
    profile TEXT NOT NULL REFERENCES profiles(id),
    character INTEGER NOT NULL CHECK (character IN (2,3)),
    catalog_id TEXT NOT NULL,
    affinity INTEGER NOT NULL DEFAULT 1 CHECK (affinity BETWEEN 0 AND 100),
    created_utc TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    last_event_utc TEXT,
    PRIMARY KEY (profile, character, catalog_id)
);

CREATE TABLE social_meetings (
    id TEXT PRIMARY KEY,
    contact TEXT NOT NULL REFERENCES social_contacts(id),
    state INTEGER NOT NULL CHECK (state BETWEEN 1 AND 4),
    due_utc INTEGER NOT NULL,
    resolved_utc TEXT,
    UNIQUE(id, contact)
);
CREATE UNIQUE INDEX one_waiting_meeting ON social_meetings(contact) WHERE state=1;

PRAGMA user_version = 3;
