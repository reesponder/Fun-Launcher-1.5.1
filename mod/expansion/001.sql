CREATE TABLE profiles (
    id TEXT PRIMARY KEY,
    save_key TEXT NOT NULL UNIQUE,
    revision INTEGER NOT NULL DEFAULT 0 CHECK (revision >= 0),
    binding_confirmed INTEGER NOT NULL DEFAULT 0 CHECK (binding_confirmed IN (0, 1)),
    created_utc TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE listings (
    id TEXT PRIMARY KEY,
    kind TEXT NOT NULL CHECK (kind IN ('property', 'vehicle')),
    asking_price INTEGER NOT NULL CHECK (asking_price > 0),
    revision INTEGER NOT NULL CHECK (revision > 0)
);

CREATE TABLE purchases (
    id TEXT PRIMARY KEY,
    profile TEXT NOT NULL REFERENCES profiles(id),
    character INTEGER NOT NULL CHECK (character IN (2, 3)),
    listing TEXT NOT NULL REFERENCES listings(id),
    listing_revision INTEGER NOT NULL,
    base_revision INTEGER NOT NULL,
    amount INTEGER NOT NULL CHECK (amount > 0),
    method TEXT NOT NULL CHECK (method IN ('cash', 'bank')),
    balance_before INTEGER NOT NULL CHECK (balance_before >= amount),
    balance_after INTEGER CHECK (balance_after >= 0),
    state TEXT NOT NULL CHECK (state IN ('prepared', 'sent', 'committed', 'cancelled', 'ambiguous')),
    created_utc TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    updated_utc TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    UNIQUE (id, profile, character, listing)
);

CREATE UNIQUE INDEX one_pending_purchase_per_profile ON purchases(profile)
    WHERE state IN ('prepared', 'sent', 'ambiguous');

CREATE TABLE ownership (
    id TEXT PRIMARY KEY,
    profile TEXT NOT NULL REFERENCES profiles(id),
    character INTEGER NOT NULL CHECK (character IN (2, 3)),
    listing TEXT NOT NULL REFERENCES listings(id),
    purchase TEXT NOT NULL UNIQUE,
    acquired_utc TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    FOREIGN KEY (purchase, profile, character, listing) REFERENCES purchases(id, profile, character, listing),
    UNIQUE (profile, listing)
);

CREATE TABLE save_checkpoints (
    profile TEXT NOT NULL REFERENCES profiles(id),
    revision INTEGER NOT NULL CHECK (revision >= 0),
    build TEXT NOT NULL,
    created_utc TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (profile, revision)
);

PRAGMA application_id = 1145198721;
PRAGMA user_version = 1;
