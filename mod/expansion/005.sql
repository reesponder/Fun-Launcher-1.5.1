CREATE TABLE resales (
    id TEXT PRIMARY KEY,
    profile TEXT NOT NULL REFERENCES profiles(id),
    asset TEXT NOT NULL,
    listing TEXT NOT NULL REFERENCES listings(id),
    character INTEGER NOT NULL CHECK (character IN (2,3)),
    base_revision INTEGER NOT NULL CHECK (base_revision >= 0),
    amount INTEGER NOT NULL CHECK (amount > 0),
    balance_before INTEGER NOT NULL CHECK (balance_before >= 0),
    balance_after INTEGER CHECK (balance_after >= 0),
    state TEXT NOT NULL CHECK (state IN ('prepared','sent','committed','cancelled','ambiguous')),
    created_utc TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP
);
CREATE UNIQUE INDEX one_pending_resale_per_profile ON resales(profile)
    WHERE state IN ('prepared','sent','ambiguous');

PRAGMA user_version=5;
