ALTER TABLE social_meetings ADD COLUMN venue TEXT NOT NULL DEFAULT 'public'
    CHECK (venue IN ('public','key-lento-trailer'));

PRAGMA user_version=6;
