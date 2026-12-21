ALTER TABLE listings ADD COLUMN minimum_price INTEGER NOT NULL DEFAULT 0
    CHECK (minimum_price >= 0 AND minimum_price <= asking_price);

PRAGMA user_version = 2;
