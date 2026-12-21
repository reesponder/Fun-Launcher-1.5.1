using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Runtime.InteropServices;
using System.Threading;

namespace DoorBreachExpansion
{
    internal sealed class ExchangeWorker : IDisposable
    {
        private const string Mapping = @"Local\GtaDoorBreach.Exchange.4";
        private const int Size = 992, Magic = 0x44425845;
        private const int State = 24, Result = 28, OwnerPid = 32, Heartbeat = 36, Modules = 40, CatalogSequence = 44;
        private const int CatalogRevision = 48, CatalogGeneration = 56, CatalogProfile = 64, CatalogBinding = 80;
        private const int Available = 96, Owned = 104, Prices = 112, Minimums = 152, Revisions = 192;
        private const int Listing = 232, Character = 236, OfferedAt = 240, Authorizer = 244;
        private const int Generation = 248, Revision = 256, Profile = 264, Binding = 280;
        private const int Amount = 296, Asking = 304, ListingRevision = 312, Funds = 320, Payment = 328;
        private const int SaveSequence = 360, SavePresent = 364, SavedGeneration = 368, SavedRevision = 376;
        private const int SavedProfile = 384, SavedBinding = 400, SavedPayment = 416;
        private const int OwnedCar = 448, Affinity = 664, MeetingState = 668, Due = 672, MeetingId = 680;
        private const int SocialState = 696, SocialAction = 700, SocialResult = 704, SocialOwner = 708;
        private const int SocialGeneration = 712, SocialRevision = 720, SocialProfile = 728, SocialBinding = 744;
        private const int SocialCharacter = 760, SnapshotSequence = 768, SnapshotSerial = 772, Observation = 776;
        private const int Idle = 0, Offered = 1, Recording = 2, Authorized = 3, Observed = 5, Settling = 6, Finished = 7;
        private const int Paid = 1, OfferChanged = 3, Cancelled = 4, Uncertain = 5, OwnedAlready = 7, RecoveryRequired = 8;
        private readonly int pid;
        private readonly string database;
        private readonly ManualResetEvent stopping = new ManualResetEvent(false);
        private readonly Thread worker;
        private int gamePid, moduleOptions, disposed;
        private volatile string status = "Disabled";

        private sealed class Offer
        {
            internal string Id, Kind;
            internal int Module;
            internal bool Legacy;
            internal long Price, Minimum;
        }

        private readonly Offer[] catalog =
        {
            new Offer { Id = "key-lento-trailer", Kind = "property", Module = 1, Price = 3200, Minimum = 2700, Legacy = true },
            new Offer { Id = "vice-beach-bay", Kind = "property", Module = 1, Price = 1800, Minimum = 1500, Legacy = true },
            new Offer { Id = "key-lento-blista", Kind = "vehicle", Module = 2, Price = 1500, Minimum = 1250 },
            new Offer { Id = "capri-estate", Kind = "property", Module = 1, Price = 18500, Minimum = 16000 },
            new Offer { Id = "rialto-estate", Kind = "property", Module = 1, Price = 19500, Minimum = 17000 },
        };

        [DllImport("kernel32.dll")]
        private static extern uint GetTickCount();

        internal ExchangeWorker(string path)
        {
            database = path;
            using (var process = Process.GetCurrentProcess()) pid = process.Id;
            worker = new Thread(Run) { IsBackground = true, Name = "DoorBreach economy" };
            worker.Start();
        }

        internal string Status { get { return status; } }

        internal void Configure(int runningGame, int options)
        {
            Interlocked.Exchange(ref gamePid, runningGame);
            Interlocked.Exchange(ref moduleOptions, options);
        }

        private void Run()
        {
            try
            {
                while (!stopping.WaitOne(120))
                {
                    int game = Volatile.Read(ref gamePid);
                    if (game <= 0 || Volatile.Read(ref moduleOptions) == 0) continue;
                    try
                    {
                        using (var file = MemoryMappedFile.OpenExisting(Mapping, MemoryMappedFileRights.ReadWrite))
                        using (var view = file.CreateViewAccessor(0, Size, MemoryMappedFileAccess.ReadWrite))
                        {
                            if (view.ReadInt32(0) == Magic && view.ReadInt32(4) == Size && view.ReadInt32(8) == 4 &&
                                view.ReadInt32(12) == game)
                                RunSession(view, game, view.ReadInt64(16));
                        }
                    }
                    catch (FileNotFoundException) { status = "Waiting for the in-game plugin"; }
                    catch (IOException error) { status = error.Message; stopping.WaitOne(750); }
                    catch (InvalidOperationException error) { status = error.Message; stopping.WaitOne(750); }
                    catch (UnauthorizedAccessException error) { status = error.Message; stopping.WaitOne(750); }
                }
            }
            finally { stopping.Dispose(); }
        }

        private bool Live(MemoryMappedViewAccessor view, int game, long epoch)
        {
            return Volatile.Read(ref gamePid) == game && view.ReadInt32(0) == Magic &&
                view.ReadInt32(12) == game && view.ReadInt64(16) == epoch;
        }

        private void RunSession(MemoryMappedViewAccessor view, int game, long epoch)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(database));
            using (var store = new ExpansionStore(database))
            {
                LoadPrices(store);
                bool recovered = false;
                uint lastCatalog = 0, lastSnapshot = 0, lastExpiry = 0;
                int snapshotVersion = 0;
                try
                {
                    do
                    {
                        if (!Live(view, game, epoch)) return;
                        uint now = GetTickCount();
                        int options = Volatile.Read(ref moduleOptions);
                        int state = view.ReadInt32(State);
                        var frame = ExpansionStatus.Read(game);
                        if (state == Observed) Finish(store, view, game, epoch);
                        if (frame == null || frame.Lineage != 3 || !frame.IsFresh(now))
                        {
                            status = "Waiting for linked save";
                            view.Write(Heartbeat, 0u);
                            continue;
                        }
                        if (!recovered)
                        {
                            recovered = Recover(store, view);
                            if (!recovered) continue;
                        }
                        if (state == Offered)
                            Authorize(store, view, frame, game, epoch, now, options);
                        if (view.ReadInt32(SocialState) == 1)
                        {
                            WorkContact(store, view, frame, options);
                            lastCatalog = 0;
                        }
                        if (now - lastSnapshot >= 3000 && (options & 2) != 0 && frame.Character != 0 &&
                            snapshotVersion != view.ReadInt32(SnapshotSerial) &&
                            store.ProfileRevision(frame.Profile, frame.Binding) == frame.Revision)
                        {
                            var vehicle = ReadObservation(view, out snapshotVersion);
                            if (vehicle != null && vehicle.Id != Guid.Empty)
                                store.SaveOwnedVehicle(frame.Profile, frame.Character, vehicle);
                            lastSnapshot = now;
                        }
                        if (now - lastExpiry >= 15000 && (options & 4) != 0 && frame.Character != 0)
                        {
                            store.ExpireMeetings(frame.Profile, frame.Character, UnixNow());
                            lastExpiry = now;
                        }
                        if (options == 0 && (state == Idle || state == Finished)) return;

                        if (view.ReadInt32(OwnerPid) != pid && (state == Authorized || state == 4)) continue;
                        if (state == Recording || state == Settling)
                        {
                            // No active handler owns this handshake once control has returned to the worker loop.
                            SetState(view, Finished, RecoveryRequired);
                            continue;
                        }
                        if (now - lastCatalog >= 750)
                        {
                            PublishCatalog(store, view, frame, options);
                            lastCatalog = now;
                        }
                        view.Write(OwnerPid, pid);
                        Thread.MemoryBarrier();
                        view.Write(Heartbeat, now);
                    } while (!stopping.WaitOne(120));
                }
                finally
                {
                    if (Live(view, game, epoch) && view.ReadInt32(OwnerPid) == pid)
                        view.Write(Heartbeat, 0u);
                }
            }
        }

        private void LoadPrices(ExpansionStore store)
        {
            string path = Path.Combine(Path.GetDirectoryName(database), "prices.txt");
            string[] lines = File.Exists(path) ? File.ReadAllLines(path) : new string[0];
            foreach (var item in catalog)
            {
                long price = item.Price, minimum = item.Minimum;
                foreach (string line in lines)
                {
                    string[] parts = line.Split(' ');
                    if (parts.Length != 3 || parts[0] != item.Id) continue;
                    if (!long.TryParse(parts[1], NumberStyles.None, CultureInfo.InvariantCulture, out price) ||
                        !long.TryParse(parts[2], NumberStyles.None, CultureInfo.InvariantCulture, out minimum) ||
                        price <= 0 || minimum <= 0 || minimum > price || price > ExpansionStore.MaxCashBalance)
                        throw new InvalidOperationException("Invalid price in prices.txt for " + item.Id);
                }
                store.RefreshMarketListing(item.Id, item.Kind, price, minimum);
            }
        }

        private void PublishCatalog(ExpansionStore store, MemoryMappedViewAccessor view, ExpansionFrame frame, int options)
        {
            long available = 0, owned = 0;
            bool matches = store.ProfileRevision(frame.Profile, frame.Binding) == frame.Revision;
            status = matches ? "Save recognized" : "Save requires reconciliation";
            int seq = view.ReadInt32(CatalogSequence) | 1;
            view.Write(CatalogSequence, seq);
            Thread.MemoryBarrier();
            view.Write(Modules, matches ? options : 0);
            view.Write(CatalogGeneration, frame.Generation);
            view.Write(CatalogRevision, frame.Revision);
            WriteId(view, CatalogProfile, frame.Profile);
            WriteId(view, CatalogBinding, frame.Binding);
            for (int i = 0; i < catalog.Length; i++)
            {
                var row = matches ? store.ReadListing(frame.Profile, catalog[i].Id) : null;
                if (row != null)
                {
                    if (!row.Owner.HasValue && !catalog[i].Legacy && (options & catalog[i].Module) != 0) available |= 1L << i;
                    else if (row.Owner == frame.Character) owned |= 1L << i;
                }
                view.Write(Prices + 8*i, row == null ? 0L : row.Price);
                view.Write(Minimums + 8*i, row == null ? 0L : row.Owner.HasValue ? row.Resale : row.Minimum);
                view.Write(Revisions + 8*i, row == null ? 0L : row.Revision);
            }
            view.Write(Available, available);
            view.Write(Owned, owned);
            VehicleState.Write(view, OwnedCar, matches ?
                store.ReadVehicle(frame.Profile, frame.Character, "key-lento-blista") : null);
            var contact = matches && (options & 4) != 0 ? store.ReadContact(frame.Profile, frame.Character) :
                new ExpansionStore.SocialState();
            view.Write(Affinity, contact.Affinity);
            view.Write(MeetingState, contact.MeetingState);
            view.Write(Due, contact.Due);
            WriteId(view, MeetingId, contact.Meeting);
            Thread.MemoryBarrier();
            view.Write(CatalogSequence, seq + 1);
        }

        private void Authorize(ExpansionStore store, MemoryMappedViewAccessor view, ExpansionFrame frame,
            int game, long epoch, uint now, int options)
        {
            view.Write(State, Recording);
            int index = view.ReadInt32(Listing);
            if (index < 0 || index >= catalog.Length || (catalog[index].Module & options) == 0 ||
                unchecked(now - view.ReadUInt32(OfferedAt)) > 6500 || frame.Character != view.ReadInt32(Character) ||
                frame.Generation != view.ReadInt64(Generation) || frame.Revision != view.ReadInt64(Revision) ||
                frame.Profile != ReadId(view, Profile) || frame.Binding != ReadId(view, Binding))
            {
                SetState(view, Finished, Cancelled);
                return;
            }
            var item = catalog[index];
            var row = store.ReadListing(frame.Profile, item.Id);
            long amount = view.ReadInt64(Amount);
            if (amount < 0)
            {
                if (row == null || row.Owner != frame.Character || row.Revision != view.ReadInt64(ListingRevision) ||
                    amount < -ExpansionStore.MaxCashBalance || row.Resale != -amount)
                {
                    SetState(view, Finished, OfferChanged);
                    return;
                }
                var sale = Guid.NewGuid();
                if (!store.PrepareResale(sale, frame.Profile, frame.Binding, frame.Revision,
                        frame.Character, item.Id, -amount, view.ReadInt64(Funds)) || !store.ClaimResale(sale))
                {
                    store.RefuseResale(sale, false, -1);
                    SetState(view, Finished, RecoveryRequired);
                    return;
                }
                if (!Live(view, game, epoch) || stopping.WaitOne(0))
                {
                    store.RefuseResale(sale, false, -1);
                    return;
                }
                WriteId(view, Payment, sale);
                view.Write(Authorizer, pid);
                SetState(view, Authorized, 0);
                return;
            }
            if (row == null || row.Owner.HasValue || row.Revision != view.ReadInt64(ListingRevision) ||
                row.Price != view.ReadInt64(Asking))
            {
                SetState(view, Finished, row != null && row.Owner.HasValue ? OwnedAlready : OfferChanged);
                return;
            }
            var operation = Guid.NewGuid();
            int observationVersion;
            var vehicle = item.Module == 2 ? ReadObservation(view, out observationVersion) : null;
            if (item.Module == 2 && (vehicle == null || vehicle.Id != Guid.Empty ||
                vehicle.Model != 0x2C2AED8CDC208C27UL || !vehicle.IsSane() ||
                Math.Abs(vehicle.Data[0].Value + 2396) > 40 || Math.Abs(vehicle.Data[1].Value + 5665) > 40))
            {
                SetState(view, Finished, OfferChanged);
                return;
            }
            string prepared = store.PreparePurchase(operation, frame.Profile, frame.Binding, frame.Revision,
                frame.Character, item.Id, row.Revision, amount, "cash", view.ReadInt64(Funds), vehicle);
            if (prepared != "prepared")
            {
                SetState(view, Finished, prepared == "reconcile-first" || prepared == "save-conflict" ?
                    RecoveryRequired : OfferChanged);
                return;
            }
            if (!Live(view, game, epoch) || stopping.WaitOne(0))
            {
                store.CancelBeforeDebit(operation);
                return;
            }
            if (!store.ClaimDispatch(operation))
            {
                SetState(view, Finished, OfferChanged);
                return;
            }
            if (!Live(view, game, epoch) || stopping.WaitOne(0))
            {
                store.RecordRefusal(operation, false, -1);
                return;
            }
            WriteId(view, Payment, operation);
            view.Write(Authorizer, pid);
            SetState(view, Authorized, 0);
        }

        private static VehicleState ReadObservation(MemoryMappedViewAccessor view, out int version)
        {
            version = 0;
            int seq = view.ReadInt32(SnapshotSequence);
            if ((seq & 1) != 0) return null;
            var observation = VehicleState.Read(view, Observation);
            int serial = view.ReadInt32(SnapshotSerial);
            Thread.MemoryBarrier();
            if (seq != view.ReadInt32(SnapshotSequence)) return null;
            version = serial;
            return observation;
        }

        private void WorkContact(ExpansionStore store, MemoryMappedViewAccessor view, ExpansionFrame frame, int options)
        {
            view.Write(SocialState, 2);
            int result = 5;
            if ((options & 4) != 0 && view.ReadInt32(SocialOwner) == pid && frame.Character == view.ReadInt32(SocialCharacter) &&
                frame.Generation == view.ReadInt64(SocialGeneration) && frame.Revision == view.ReadInt64(SocialRevision) &&
                frame.Profile == ReadId(view, SocialProfile) && frame.Binding == ReadId(view, SocialBinding) &&
                store.ProfileRevision(frame.Profile, frame.Binding) == frame.Revision)
                result = store.SocialAction(frame.Profile, frame.Character, UnixNow(), view.ReadInt32(SocialAction));
            view.Write(SocialResult, result);
            Thread.MemoryBarrier();
            view.Write(SocialState, 3);
        }

        private static long UnixNow()
        {
            return (long)(DateTime.UtcNow - new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc)).TotalSeconds;
        }

        private bool Recover(ExpansionStore store, MemoryMappedViewAccessor view)
        {
            int seq = view.ReadInt32(SaveSequence);
            if ((seq & 1) != 0 || view.ReadInt32(SavePresent) == 0) return false;
            var profile = ReadId(view, SavedProfile);
            var key = ReadId(view, SavedBinding);
            var id = ReadId(view, SavedPayment);
            long before = view.ReadInt64(SavedPayment + 16), after = view.ReadInt64(SavedPayment + 24);
            long revision = view.ReadInt64(SavedRevision);
            long generation = view.ReadInt64(SavedGeneration);
            Thread.MemoryBarrier();
            if (seq != view.ReadInt32(SaveSequence)) return false;
            if (id != Guid.Empty && generation > 0 && revision > 0 && store.ProfileRevision(profile, key) == revision - 1)
            {
                if (after > before) store.AcknowledgeResale(id, before, after, "1.0.2.1", profile, revision);
                else store.AcknowledgeDebit(id, before, after, "1.0.2.1", profile, revision);
            }
            store.RecoverAfterDisconnect();
            return true;
        }

        private void Finish(ExpansionStore store, MemoryMappedViewAccessor view, int game, long epoch)
        {
            view.Write(State, Settling);
            var id = ReadId(view, Payment);
            int outcome = view.ReadInt32(Result);
            bool resale = view.ReadInt64(Amount) < 0;
            var before = view.ReadInt64(Payment + 16);
            var after = view.ReadInt64(Payment + 24);
            if (outcome == Paid)
            {
                string settled = resale ? store.AcknowledgeResale(id, before, after, "1.0.2.1") :
                    store.AcknowledgeDebit(id, before, after, "1.0.2.1");
                if (settled != "committed") outcome = RecoveryRequired;
            }
            else if (id != Guid.Empty)
            {
                if (resale) store.RefuseResale(id, outcome == Uncertain, after);
                else store.RecordRefusal(id, outcome == Uncertain, after);
            }
            if (Live(view, game, epoch)) SetState(view, Finished, outcome);
        }

        private static void SetState(MemoryMappedViewAccessor view, int state, int result)
        {
            view.Write(Result, result);
            Thread.MemoryBarrier();
            view.Write(State, state);
        }

        private static Guid ReadId(MemoryMappedViewAccessor view, int offset)
        {
            var bytes = new byte[16];
            view.ReadArray(offset, bytes, 0, bytes.Length);
            return new Guid(bytes);
        }

        private static void WriteId(MemoryMappedViewAccessor view, int offset, Guid id)
        {
            var bytes = id.ToByteArray();
            view.WriteArray(offset, bytes, 0, bytes.Length);
        }

        public void Dispose()
        {
            if (Interlocked.Exchange(ref disposed, 1) != 0) return;
            try { stopping.Set(); }
            catch (ObjectDisposedException) { }
            worker.Join(650);
        }
    }
}
