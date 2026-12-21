ALTER TABLE vehicle_records ADD COLUMN plate TEXT CHECK (length(plate) BETWEEN 1 AND 8);
ALTER TABLE vehicle_records ADD COLUMN mod_items TEXT CHECK (length(mod_items) <= 287);
ALTER TABLE purchase_vehicle_snapshots ADD COLUMN plate TEXT CHECK (length(plate) BETWEEN 1 AND 8);
ALTER TABLE purchase_vehicle_snapshots ADD COLUMN mod_items TEXT CHECK (length(mod_items) <= 287);

PRAGMA user_version=7;
