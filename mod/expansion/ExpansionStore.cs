using System;
using System.IO;

namespace DoorBreachExpansion
{
    internal sealed class ExpansionStore : IDisposable
    {
        private readonly Sqlite db;
        private const long ApplicationId = 1145198721;
        internal const long MaxCashBalance = 999999999;

        internal ExpansionStore(string path)
        {
            db = new Sqlite(path);
            try
            {
                Transaction(delegate
                {
                    long version = ReadInteger("PRAGMA user_version;");
                    long application = ReadInteger("PRAGMA application_id;");
                    if (version == 0 && application == 0) { Migrate("001"); version = 1; }
                    else if (application != ApplicationId || version < 1 || version > 8)
                        throw new InvalidOperationException("Unsupported expansion database format");
                    if (version == 1) { Migrate("002"); version = 2; }
                    if (version == 2) { Migrate("003"); version = 3; }
                    if (version == 3) { Migrate("004"); version = 4; }
                    if (version == 4) { Migrate("005"); version = 5; }
                    if (version == 5) { Migrate("006"); version = 6; }
                    if (version == 6) { Migrate("007"); version = 7; }
                    if (version == 7) Migrate("008");
                });

                using (var check = db.Prepare("PRAGMA quick_check(1);"))
                    if (!check.Next() || check.Text(0) != "ok")
                        throw new InvalidOperationException("Expansion database failed integrity check");
            }
            catch { db.Dispose(); throw; }
        }

        private void Migrate(string version)
        {
            using (var stream = typeof(ExpansionStore).Assembly.GetManifestResourceStream("DoorBreachExpansion." + version + ".sql"))
            {
                if (stream == null) throw new InvalidOperationException("Missing SQLite migration " + version);
                using (var reader = new StreamReader(stream)) db.Exec(reader.ReadToEnd());
            }
        }

        internal void RegisterProfile(Guid profile, Guid saveKey, string build)
        {
            if (profile == Guid.Empty || saveKey == Guid.Empty) throw new ArgumentException("Empty story identity");
            Transaction(delegate
            {
                using (var insert = db.Prepare("INSERT INTO profiles(id,save_key) VALUES(?1,?2);"))
                    insert.Bind(1, Id(profile)).Bind(2, Id(saveKey)).Execute();
                Checkpoint(profile, 0, build);
            });
        }

        internal Tuple<Guid, Guid> BootstrapProfile(string build)
        {
            Tuple<Guid, Guid> candidate = null;
            using (var read = db.Prepare("SELECT id,save_key,revision,binding_confirmed FROM profiles LIMIT 2;"))
            {
                if (read.Next())
                {
                    if (read.Number(2) != 0 || read.Number(3) != 0) return null;
                    candidate = Tuple.Create(Guid.Parse(read.Text(0)), Guid.Parse(read.Text(1)));
                    if (read.Next()) return null;
                }
            }
            if (candidate == null)
            {
                candidate = Tuple.Create(Guid.NewGuid(), Guid.NewGuid());
                RegisterProfile(candidate.Item1, candidate.Item2, build);
            }
            return candidate;
        }

        internal bool ConfirmProfile(Guid profile, Guid binding, long revision)
        {
            using (var update = db.Prepare(@"
                UPDATE profiles SET binding_confirmed=1 WHERE id=?1 AND save_key=?2 AND revision=?3;"))
                update.Bind(1, Id(profile)).Bind(2, Id(binding)).Bind(3, revision).Execute();
            return db.Changes == 1;
        }

        internal void UpdateListing(string listing, string kind, long asking, long revision)
        {
            using (var insert = db.Prepare(@"
                INSERT INTO listings(id,kind,asking_price,revision) VALUES(?1,?2,?3,?4)
                ON CONFLICT(id) DO UPDATE SET asking_price=excluded.asking_price,revision=excluded.revision, minimum_price=0
                WHERE listings.kind=excluded.kind AND listings.revision<excluded.revision;"))
                insert.Bind(1, listing).Bind(2, kind).Bind(3, asking).Bind(4, revision).Execute();
        }

        internal void RefreshMarketListing(string id, string kind, long price, long minPrice)
        {
            using (var insert = db.Prepare(@"
                INSERT INTO listings(id,kind,asking_price,revision,minimum_price) VALUES(?1,?2,?3,1,?4)
                ON CONFLICT(id) DO UPDATE SET asking_price=excluded.asking_price,
                    minimum_price=excluded.minimum_price, revision=listings.revision+1
                WHERE listings.kind=excluded.kind AND
                    (listings.asking_price!=excluded.asking_price OR listings.minimum_price!=excluded.minimum_price);"))
                insert.Bind(1, id).Bind(2, kind).Bind(3, price).Bind(4, minPrice).Execute();
        }

        internal long ProfileRevision(Guid profile, Guid key)
        {
            using (var read = db.Prepare("SELECT revision FROM profiles WHERE id=?1 AND save_key=?2 AND binding_confirmed=1;"))
            {
                read.Bind(1, Id(profile)).Bind(2, Id(key));
                return read.Next() ? read.Number(0) : -1;
            }
        }

        internal sealed class ListingState
        {
            internal long Price, Minimum, Revision;
            internal long Resale;
            internal int? Owner;
        }

        internal ListingState ReadListing(Guid profile, string listing)
        {
            using (var read = db.Prepare(@"
                SELECT l.asking_price, coalesce(nullif(l.minimum_price,0),l.asking_price), l.revision,
                    coalesce(o.character,0), coalesce(p.amount/2,0)
                FROM listings l LEFT JOIN ownership o ON l.id=o.listing AND o.profile=?1
                LEFT JOIN purchases p ON p.id=o.purchase WHERE l.id=?2;"))
            {
                if (!read.Bind(1, Id(profile)).Bind(2, listing).Next()) return null;
                int owner = (int)read.Number(3);
                return new ListingState { Price=read.Number(0), Minimum=read.Number(1), Revision=read.Number(2),
                    Owner = owner != 0 ? (int?)owner : null, Resale = read.Number(4) };
            }
        }

        internal string PreparePurchase(Guid operation, Guid profile, Guid saveKey, long loadedRevision,
            int character, string listing, long listingRevision, long confirmedPrice, string method,
            long observedBalance, VehicleState testVehicle = null)
        {
            if (operation == Guid.Empty || profile == Guid.Empty || saveKey == Guid.Empty)
                throw new ArgumentException("Empty purchase identity");
            if (method != "cash") return "payment-unavailable";
            if (confirmedPrice <= 0 || observedBalance < confirmedPrice) return "insufficient";
            string result = "prepared";
            Transaction(delegate
            {
                using (var existing = db.Prepare(@"
                    SELECT profile,character,listing,listing_revision,amount,method,state FROM purchases WHERE id=?1;"))
                {
                    existing.Bind(1, Id(operation));
                    if (existing.Next())
                    {
                        result = existing.Text(0) == Id(profile) && existing.Number(1) == character &&
                            existing.Text(2) == listing && existing.Number(3) == listingRevision &&
                            existing.Number(4) == confirmedPrice && existing.Text(5) == method
                            ? existing.Text(6) : "identity-conflict";
                        return;
                    }
                }
                using (var anchor = db.Prepare("SELECT revision FROM profiles WHERE id=?1 AND save_key=?2 AND binding_confirmed=1;"))
                {
                    anchor.Bind(1, Id(profile)).Bind(2, Id(saveKey));
                    if (!anchor.Next() || anchor.Number(0) != loadedRevision) { result = "save-conflict"; return; }
                }
                if (PendingMoney(profile)) { result = "reconcile-first"; return; }
                var kind = "";
                using (var offer = db.Prepare(@"
                    SELECT kind FROM listings WHERE id=?1 AND revision=?2
                        AND ?3 BETWEEN coalesce(nullif(minimum_price,0),asking_price) AND asking_price
                        AND NOT EXISTS(SELECT 1 FROM ownership WHERE profile=?4 AND listing=?1);"))
                {
                    if (!offer.Bind(1, listing).Bind(2, listingRevision).Bind(3, confirmedPrice).Bind(4, Id(profile)).Next())
                    { result = "offer-unavailable"; return; }
                    kind = offer.Text(0);
                }
                if (kind == "vehicle" && (testVehicle == null || !testVehicle.IsSane() || testVehicle.State != 1))
                { result = "vehicle-unavailable"; return; }

                using (var insert = db.Prepare(@"
                    INSERT INTO purchases(id,profile,character,listing,listing_revision,base_revision,amount,method,balance_before,state)
                    VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,'prepared');"))
                    insert.Bind(1, Id(operation)).Bind(2, Id(profile)).Bind(3, character).Bind(4, listing)
                        .Bind(5, listingRevision).Bind(6, loadedRevision).Bind(7, confirmedPrice).Bind(8, method)
                        .Bind(9, observedBalance).Execute();
                if (kind == "vehicle") SavePendingVehicle(operation, testVehicle);
            });
            return result;
        }

        private bool PendingMoney(Guid profile)
        {
            using (var busy = db.Prepare(@"
                SELECT 1 FROM purchases WHERE profile=?1 AND state IN ('prepared','sent','ambiguous')
                UNION ALL SELECT 1 FROM resales WHERE profile=?1 AND state IN ('prepared','sent','ambiguous') LIMIT 1;"))
                return busy.Bind(1, Id(profile)).Next();
        }

        internal bool PrepareResale(Guid operation, Guid profile, Guid key, long revision,
            int person, string listing, long amount, long balance)
        {
            if (operation == Guid.Empty || balance < 0 || amount <= 0 || amount > MaxCashBalance || balance > MaxCashBalance - amount)
                return false;
            bool prepared = false;
            Transaction(delegate
            {
                if (ProfileRevision(profile, key) != revision || PendingMoney(profile)) return;
                using (var insert = db.Prepare(@"
                    INSERT INTO resales(id,profile,asset,listing,character,base_revision,amount,balance_before,state)
                    SELECT ?1,o.profile,o.id,o.listing,o.character,?5,?6,?7,'prepared'
                    FROM ownership o JOIN purchases p ON p.id=o.purchase
                    LEFT JOIN vehicle_records v ON v.asset=o.id
                    WHERE o.profile=?2 AND o.character=?3 AND o.listing=?4 AND p.amount/2=?6
                        AND (v.asset IS NULL OR v.status=1)
                        AND NOT EXISTS(SELECT 1 FROM garage_parking g WHERE g.garage=o.id OR g.vehicle=o.id)
                        AND NOT EXISTS(SELECT 1 FROM social_meetings m JOIN social_contacts c ON c.id=m.contact
                            WHERE c.profile=o.profile AND c.character=o.character AND m.state=1 AND m.venue=o.listing);"))
                    insert.Bind(1, Id(operation)).Bind(2, Id(profile)).Bind(3, person).Bind(4, listing)
                        .Bind(5, revision).Bind(6, amount).Bind(7, balance).Execute();
                prepared = db.Changes == 1;
            });
            return prepared;
        }

        internal bool ClaimResale(Guid operation)
        {
            using (var update = db.Prepare(@"
                UPDATE resales SET state='sent' WHERE id=?1 AND state='prepared'
                    AND EXISTS(SELECT 1 FROM ownership WHERE id=resales.asset)
                    AND EXISTS(SELECT 1 FROM profiles p WHERE p.id=resales.profile AND p.revision=resales.base_revision);"))
                update.Bind(1, Id(operation)).Execute();
            return db.Changes == 1;
        }

        internal void RefuseResale(Guid operation, bool unknown, long observedAfter)
        {
            using (var update = db.Prepare(@"
                UPDATE resales SET state=?2,balance_after=NULLIF(?3,-1) WHERE id=?1 AND state IN ('prepared','sent');"))
                update.Bind(1, Id(operation)).Bind(2, unknown ? "ambiguous" : "cancelled")
                    .Bind(3, Math.Max(-1, observedAfter)).Execute();
        }

        internal string AcknowledgeResale(Guid operation, long before, long after, string build,
            Guid? recoveredProfile = null, long loadedRevision = -1)
        {
            string result = "unknown-operation";
            Transaction(delegate
            {
                using (var query = db.Prepare("SELECT profile,asset,base_revision,amount,balance_before,state FROM resales WHERE id=?1;"))
                {
                    if (!query.Bind(1, Id(operation)).Next()) return;
                    string profile = query.Text(0);
                    string asset = query.Text(1);
                    long oldRevision = query.Number(2);
                    result = query.Text(5);
                    if (recoveredProfile.HasValue &&
                        (Id(recoveredProfile.Value) != profile || loadedRevision - 1 != oldRevision)) return;
                    if (result != "sent" && (result != "ambiguous" || !recoveredProfile.HasValue)) return;
                    if (before != query.Number(4) || after != before + query.Number(3))
                    {
                        RefuseResale(operation, true, after);
                        result = "ambiguous";
                        return;
                    }
                    using (var owned = db.Prepare("SELECT 1 FROM ownership WHERE id=?1 AND profile=?2;"))
                        if (!owned.Bind(1, asset).Bind(2, profile).Next()) { result = "ambiguous"; return; }
                    using (var update = db.Prepare("UPDATE profiles SET revision=revision+1 WHERE id=?1 AND revision=?2;"))
                        update.Bind(1, profile).Bind(2, oldRevision).Execute();
                    if (db.Changes != 1) { result = "ambiguous"; return; }
                    using (var remove = db.Prepare("DELETE FROM ownership WHERE id=?1 AND profile=?2;"))
                        remove.Bind(1, asset).Bind(2, profile).Execute();
                    Checkpoint(Guid.Parse(profile), checked(oldRevision + 1), build);
                    using (var finish = db.Prepare("UPDATE resales SET state='committed',balance_after=?2 WHERE id=?1;"))
                        finish.Bind(1, Id(operation)).Bind(2, after).Execute();
                    result = "committed";
                }
            });
            return result;
        }

        private void SavePendingVehicle(Guid operation, VehicleState vehicle)
        {
            using (var insert = db.Prepare(@"
                INSERT INTO purchase_vehicle_snapshots(purchase,model,x,y,z,heading,body,engine,tank,dirt,cabin,locked,plate,mod_items)
                VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14);"))
            {
                insert.Bind(1, Id(operation)).Bind(2, vehicle.Model.ToString("X16"));
                for (int i = 0; i < vehicle.Data.Length; ++i) insert.Real(3 + i, vehicle.Data[i]);
                insert.Bind(12, vehicle.Locked).Bind(13, vehicle.Plate).Bind(14, vehicle.ModItemsText()).Execute();
            }
        }

        internal VehicleState ReadVehicle(Guid profile, int character, string listing)
        {
            using (var read = db.Prepare(@"
                SELECT v.asset,v.model,v.x,v.y,v.z,v.heading,v.body,v.engine,v.tank,v.dirt,v.cabin,v.locked,
                    CASE WHEN v.status=1 THEN CASE garage.listing
                        WHEN 'vice-beach-bay' THEN 4 WHEN 'capri-estate' THEN 5 WHEN 'rialto-estate' THEN 6 ELSE 1 END
                        ELSE v.status END,
                    v.plate,v.mod_items
                FROM vehicle_records v JOIN ownership o ON o.id=v.asset
                LEFT JOIN garage_parking g ON g.vehicle=v.asset
                LEFT JOIN ownership garage ON garage.id=g.garage
                WHERE o.profile=?1 AND o.character=?2 AND o.listing=?3;"))
                return read.Bind(1, Id(profile)).Bind(2, character).Bind(3, listing).Next() ? VehicleState.ReadStored(read) : null;
        }

        internal void SaveOwnedVehicle(Guid profile, int character, VehicleState vehicle)
        {
            if (vehicle == null || vehicle.Id == Guid.Empty || !vehicle.IsSane()) return;
            Transaction(delegate
            {
                using (var update = db.Prepare(@"
                    UPDATE vehicle_records SET x=?1,y=?2,z=?3,heading=?4,body=?5,engine=?6,tank=?7,dirt=?8,cabin=?9,
                        locked=?10,status=?11,observed_utc=CURRENT_TIMESTAMP,
                        plate=coalesce(?16,plate),mod_items=coalesce(?17,mod_items)
                    WHERE asset=?12 AND model=?13 AND status!=3 AND
                        EXISTS(SELECT 1 FROM ownership WHERE id=?12 AND profile=?14 AND character=?15);"))
                {
                    for (int i = 0; i < vehicle.Data.Length; ++i) update.Real(1 + i, vehicle.Data[i]);
                    update.Bind(10, vehicle.Locked).Bind(11, vehicle.State >= 4 ? 1 : vehicle.State).Bind(12, Id(vehicle.Id))
                        .Bind(13, vehicle.Model.ToString("X16")).Bind(14, Id(profile)).Bind(15, character)
                        .Bind(16, vehicle.Plate).Bind(17, vehicle.ModItemsText()).Execute();
                }
                if (db.Changes != 1) return;
                string garageListing = vehicle.ParkingLocation();
                if (garageListing != null)
                {
                    if (vehicle.IsParkingAt(garageListing))
                        using (var park = db.Prepare(@"
                        INSERT INTO garage_parking(vehicle,garage)
                        SELECT ?1,o.id FROM ownership o WHERE o.profile=?2 AND o.character=?3 AND o.listing=?4
                            AND NOT EXISTS(SELECT 1 FROM resales r WHERE (r.asset=o.id OR r.asset=?1)
                                AND r.state IN ('prepared','sent','ambiguous'))
                            AND NOT EXISTS(SELECT 1 FROM garage_parking taken WHERE taken.garage=o.id AND taken.vehicle<>?1)
                        ON CONFLICT(vehicle) DO UPDATE SET garage=excluded.garage,parked_utc=CURRENT_TIMESTAMP
                        WHERE garage_parking.garage<>excluded.garage;"))
                            park.Bind(1, Id(vehicle.Id)).Bind(2, Id(profile)).Bind(3, character).Bind(4, garageListing).Execute();
                    using (var prune = db.Prepare(@"
                        DELETE FROM garage_parking WHERE vehicle=?1 AND garage NOT IN
                            (SELECT id FROM ownership WHERE profile=?2 AND character=?3 AND listing=?4);"))
                        prune.Bind(1, Id(vehicle.Id)).Bind(2, Id(profile)).Bind(3, character).Bind(4, garageListing).Execute();
                }
                else using (var leave = db.Prepare("DELETE FROM garage_parking WHERE vehicle=?1;"))
                    leave.Bind(1, Id(vehicle.Id)).Execute();
            });
        }

        private const string ContactCatalog = "nora-key-lento";
        private const string HomeVenue = "key-lento-trailer";

        internal sealed class SocialState
        {
            internal int Affinity, MeetingState;
            internal long Due;
            internal Guid Meeting;
        }

        internal SocialState ReadContact(Guid profile, int character)
        {
            using (var read = db.Prepare(@"
                SELECT c.affinity, CASE WHEN m.venue=?4 THEN 2 ELSE coalesce(m.state,0) END,
                    coalesce(m.due_utc,0), coalesce(m.id,'')
                FROM social_contacts c LEFT JOIN social_meetings m ON m.contact=c.id AND m.state=1
                WHERE c.profile=?1 AND c.character=?2 AND c.catalog_id=?3;"))
            {
                if (!read.Bind(1, Id(profile)).Bind(2, character).Bind(3, ContactCatalog).Bind(4, HomeVenue).Next())
                    return new SocialState();
                return new SocialState { Affinity = (int)read.Number(0), MeetingState = (int)read.Number(1),
                    Due = read.Number(2), Meeting = read.Text(3) == "" ? Guid.Empty : Guid.Parse(read.Text(3)) };
            }
        }

        internal void ExpireMeetings(Guid profile, int character, long now)
        {
            using (var update = db.Prepare(@"
                UPDATE social_meetings SET state=4,resolved_utc=CURRENT_TIMESTAMP
                WHERE state=1 AND due_utc<?1 AND EXISTS(SELECT 1 FROM social_contacts c
                    WHERE c.id=social_meetings.contact AND c.profile=?2 AND c.character=?3);"))
                update.Bind(1, now).Bind(2, Id(profile)).Bind(3, character).Execute();
        }

        internal int SocialAction(Guid profile, int character, long now, int action)
        {
            int result = 5; // No applicable action.
            if (character != 2 && character != 3) return result;
            Transaction(delegate
            {
                ExpireMeetings(profile, character, now);
                string contact = null;
                bool cooldown = false;
                using (var check = db.Prepare(@"
                    SELECT id,coalesce(last_event_utc>datetime('now','-15 minutes'),0)
                    FROM social_contacts WHERE profile=?1 AND character=?2 AND catalog_id=?3;"))
                {
                    if (check.Bind(1, Id(profile)).Bind(2, character).Bind(3, ContactCatalog).Next())
                    {
                        contact = check.Text(0);
                        cooldown = check.Number(1) != 0;
                    }
                }
                if (action == 1 && contact == null)
                {
                    using (var add = db.Prepare(@"
                        INSERT INTO social_contacts(id,profile,character,catalog_id) VALUES(?1,?2,?3,?4);"))
                        add.Bind(1, Id(Guid.NewGuid())).Bind(2, Id(profile)).Bind(3, character).Bind(4, ContactCatalog).Execute();
                    result = 1;
                }
                else if ((action == 2 || action == 5) && contact != null && !cooldown)
                {
                    string venue = action == 2 ? "public" : HomeVenue;
                    if (action == 5)
                        using (var home = db.Prepare("SELECT 1 FROM ownership WHERE profile=?1 AND character=?2 AND listing=?3;"))
                            if (!home.Bind(1, Id(profile)).Bind(2, character).Bind(3, venue).Next()) return;
                    using (var invite = db.Prepare(@"
                        INSERT OR IGNORE INTO social_meetings(id,contact,state,due_utc,venue) VALUES(?1,?2,1,?3,?4);"))
                        invite.Bind(1, Id(Guid.NewGuid())).Bind(2, contact).Bind(3, now + 900).Bind(4, venue).Execute();
                    result = db.Changes == 1 ? (action == 2 ? 2 : 7) : 5;
                }
                else if ((action == 3 || action == 4) && contact != null)
                {
                    using (var resolve = db.Prepare(@"
                        UPDATE social_meetings SET state=?2,resolved_utc=CURRENT_TIMESTAMP WHERE contact=?1 AND state=1;"))
                        resolve.Bind(1, contact).Bind(2, action == 3 ? 2 : 3).Execute();
                    if (db.Changes == 1)
                    {
                        using (var update = db.Prepare(@"
                            UPDATE social_contacts SET affinity=min(100,affinity+?2),last_event_utc=CURRENT_TIMESTAMP
                            WHERE id=?1;"))
                            update.Bind(1, contact).Bind(2, action == 3 ? 2 : 0).Execute();
                        result = action == 3 ? 3 : 4;
                    }
                }
                else if (cooldown) result = 6;
            });
            return result;
        }

        internal bool ClaimDispatch(Guid operation)
        {
            bool claimed = false;
            Transaction(delegate
            {
                using (var update = db.Prepare(@"
                    UPDATE purchases SET state='sent',updated_utc=CURRENT_TIMESTAMP
                    WHERE id=?1 AND state='prepared' AND method='cash'
                      AND EXISTS(SELECT 1 FROM profiles p WHERE p.id=purchases.profile
                                 AND p.binding_confirmed=1 AND p.revision=purchases.base_revision)
                      AND EXISTS(SELECT 1 FROM listings l WHERE l.id=purchases.listing
                                 AND l.revision=purchases.listing_revision
                                 AND purchases.amount BETWEEN coalesce(nullif(l.minimum_price,0),l.asking_price) AND l.asking_price)
                      AND NOT EXISTS(SELECT 1 FROM ownership o WHERE o.profile=purchases.profile
                                     AND o.listing=purchases.listing);"))
                    update.Bind(1, Id(operation)).Execute();
                claimed = db.Changes == 1;
                if (!claimed) CancelBeforeDebit(operation);
            });
            return claimed;
        }

        internal void RecoverAfterDisconnect()
        {
            Transaction(delegate
            {
                db.Exec("UPDATE purchases SET state='cancelled',updated_utc=CURRENT_TIMESTAMP WHERE state='prepared';");
                db.Exec("UPDATE purchases SET state='ambiguous',updated_utc=CURRENT_TIMESTAMP WHERE state='sent';");
                db.Exec("UPDATE resales SET state='cancelled' WHERE state='prepared';");
                db.Exec("UPDATE resales SET state='ambiguous' WHERE state='sent';");
            });
        }

        internal void CancelBeforeDebit(Guid operation)
        {
            using (var update = db.Prepare(@"
                UPDATE purchases SET state='cancelled',updated_utc=CURRENT_TIMESTAMP WHERE id=?1 AND state='prepared';"))
                update.Bind(1, Id(operation)).Execute();
        }

        internal void RecordRefusal(Guid operation, bool unknown, long observedAfter)
        {
            using (var update = db.Prepare(@"
                UPDATE purchases SET state=?2,balance_after=NULLIF(?3,-1),updated_utc=CURRENT_TIMESTAMP
                WHERE id=?1 AND state='sent';"))
                update.Bind(1, Id(operation)).Bind(2, unknown ? "ambiguous" : "cancelled")
                    .Bind(3, Math.Max(-1, observedAfter)).Execute();
        }

        // Only call for a current, authenticated engine acknowledgement of this exact command.
        internal string AcknowledgeDebit(Guid operation, long observedBefore, long observedAfter, string build,
            Guid? recoveredProfile = null, long loadedRevision = -1)
        {
            string result = "unknown-operation";
            Transaction(delegate
            {
                using (var select = db.Prepare(@"
                    SELECT profile,character,listing,base_revision,amount,balance_before,state
                    FROM purchases WHERE id=?1;"))
                {
                    if (!select.Bind(1, Id(operation)).Next()) return;
                    result = select.Text(6);
                    string profile = select.Text(0);
                    long revision = select.Number(3);
                    if (recoveredProfile.HasValue &&
                        (Id(recoveredProfile.Value) != profile || loadedRevision - 1 != revision)) return;
                    if (result != "sent" && (result != "ambiguous" || !recoveredProfile.HasValue)) return;
                    if (observedBefore != select.Number(5) || observedAfter < 0 ||
                        observedAfter != observedBefore - select.Number(4))
                    {
                        Finish(operation, "ambiguous", Math.Max(-1, observedAfter));
                        result = "ambiguous";
                        return;
                    }
                    using (var update = db.Prepare("UPDATE profiles SET revision=revision+1 WHERE id=?1 AND revision=?2;"))
                        update.Bind(1, profile).Bind(2, revision).Execute();
                    if (db.Changes != 1)
                    {
                        Finish(operation, "ambiguous", observedAfter);
                        result = "ambiguous";
                        return;
                    }
                    string assetId = Id(Guid.NewGuid());
                    using (var asset = db.Prepare(@"
                        INSERT INTO ownership(id,profile,character,listing,purchase) VALUES(?1,?2,?3,?4,?5);"))
                        asset.Bind(1, assetId).Bind(2, profile).Bind(3, select.Number(1))
                            .Bind(4, select.Text(2)).Bind(5, Id(operation)).Execute();
                    using (var vehicle = db.Prepare(@"
                        INSERT INTO vehicle_records(asset,model,x,y,z,heading,body,engine,tank,dirt,cabin,locked,status,plate,mod_items)
                        SELECT ?1,model,x,y,z,heading,body,engine,tank,dirt,cabin,locked,1,plate,mod_items
                        FROM purchase_vehicle_snapshots WHERE purchase=?2;"))
                        vehicle.Bind(1, assetId).Bind(2, Id(operation)).Execute();
                    Checkpoint(Guid.Parse(profile), checked(revision + 1), build);
                    Finish(operation, "committed", observedAfter);
                    result = "committed";
                }
            });
            return result;
        }

        private void Finish(Guid operation, string state, long observedAfter)
        {
            using (var update = db.Prepare(@"
                UPDATE purchases SET state=?2,balance_after=NULLIF(?3,-1),updated_utc=CURRENT_TIMESTAMP WHERE id=?1;"))
                update.Bind(1, Id(operation)).Bind(2, state).Bind(3, observedAfter).Execute();
        }

        private void Checkpoint(Guid profile, long revision, string build)
        {
            using (var insert = db.Prepare("INSERT INTO save_checkpoints(profile,revision,build) VALUES(?1,?2,?3);"))
                insert.Bind(1, Id(profile)).Bind(2, revision).Bind(3, build).Execute();
        }

        private long ReadInteger(string sql)
        {
            using (var query = db.Prepare(sql))
            {
                if (!query.Next()) throw new InvalidOperationException("Missing SQLite metadata");
                return query.Number(0);
            }
        }

        private void Transaction(Action action)
        {
            db.Exec("BEGIN IMMEDIATE;");
            try { action(); db.Exec("COMMIT;"); }
            catch { db.Exec("ROLLBACK;"); throw; }
        }

        private static string Id(Guid id) { return id.ToString("N"); }
        public void Dispose() { db.Dispose(); }
    }
}
