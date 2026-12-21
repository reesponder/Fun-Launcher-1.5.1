using System;
using System.Diagnostics;
using System.IO;
using System.Threading;
using System.Threading.Tasks;

namespace DoorBreachExpansion
{
    internal static class JournalSmoke
    {
        private static void Equal(object expected, object actual)
        {
            if (!object.Equals(expected, actual))
                throw new InvalidOperationException("Expected " + expected + ", got " + actual);
        }

        public static void Main(string[] args)
        {
            if (args.Length == 3 && args[0] == "interrupt")
            {
                using (var store = new ExpansionStore(args[1]))
                {
                    Equal(true, store.ClaimDispatch(Guid.Parse(args[2])));
                    using (var raw = new Sqlite(args[1]))
                    {
                        raw.Exec("BEGIN IMMEDIATE;");
                        raw.Exec("UPDATE purchases SET balance_after=1000 WHERE state='sent';");
                        Console.WriteLine("ready");
                        Thread.Sleep(Timeout.Infinite);
                    }
                }
                return;
            }
            string path = args[0];
            if (File.Exists(path)) throw new IOException("Refusing to reuse a test database");
            Guid profile = Guid.NewGuid(), binding = Guid.NewGuid(), purchase = Guid.NewGuid();
            Guid interrupted = Guid.NewGuid(), abandoned = Guid.NewGuid(), other = Guid.NewGuid();
            var vehicle = new VehicleState { State = 1, Model = 0x2C2AED8CDC208C27UL,
                Plate = "KL 143A", ModItems = new[] { 0x13011400u, 0x169300FEu } };
            for (int i = 0; i < 4; ++i) vehicle.Data[i] = i;
            using (var store = new ExpansionStore(path))
            {
                store.RegisterProfile(profile, binding, "test");
                Equal(true, store.ConfirmProfile(profile, binding, 0));
                store.UpdateListing("test-apt", "property", 5000, 1);
                store.UpdateListing("test-car", "vehicle", 2000, 1);
                Guid repriced = Guid.NewGuid();
                Equal("prepared", store.PreparePurchase(repriced, profile, binding, 0, 3, "test-car", 1, 2000, "cash", 3000, vehicle));
                store.UpdateListing("test-car", "vehicle", 2100, 2);
                Equal(false, store.ClaimDispatch(repriced));
                Equal("cancelled", store.PreparePurchase(repriced, profile, binding, 0, 3, "test-car", 1, 2000, "cash", 3000));
                store.UpdateListing("test-car", "vehicle", 2000, 3);
                Equal("insufficient", store.PreparePurchase(purchase, profile, binding, 0, 3, "test-apt", 1, 5000, "cash", 4999));
                Equal("save-conflict", store.PreparePurchase(purchase, profile, Guid.NewGuid(), 0, 3, "test-apt", 1, 5000, "cash", 8000));
                Equal("offer-unavailable", store.PreparePurchase(purchase, profile, binding, 0, 3, "test-apt", 2, 5000, "cash", 8000));
                Equal("prepared", store.PreparePurchase(purchase, profile, binding, 0, 3, "test-apt", 1, 5000, "cash", 8000));
                Equal("prepared", store.PreparePurchase(purchase, profile, binding, 0, 3, "test-apt", 1, 5000, "cash", 8000));
                Equal("identity-conflict", store.PreparePurchase(purchase, profile, binding, 0, 2, "test-apt", 1, 5000, "cash", 8000));
                Equal(true, store.ClaimDispatch(purchase));
                Equal(false, store.ClaimDispatch(purchase));
                Equal("committed", store.AcknowledgeDebit(purchase, 8000, 3000, "test"));
                Equal("committed", store.AcknowledgeDebit(purchase, 8000, 3000, "test"));
                Equal("save-conflict", store.PreparePurchase(other, profile, binding, 0, 3, "test-car", 3, 2000, "cash", 3000));
                Equal("payment-unavailable", store.PreparePurchase(other, profile, binding, 1, 2, "test-apt", 1, 5000, "bank", 6000));
                Equal("offer-unavailable", store.PreparePurchase(other, profile, binding, 1, 2, "test-apt", 1, 5000, "cash", 6000));
                Equal("prepared", store.PreparePurchase(abandoned, profile, binding, 1, 3, "test-car", 3, 2000, "cash", 3000, vehicle));
            }
            using (var store = new ExpansionStore(path))
            {
                store.RecoverAfterDisconnect();
                Equal(false, store.ClaimDispatch(abandoned));
                Equal("prepared", store.PreparePurchase(interrupted, profile, binding, 1, 3, "test-car", 3, 2000, "cash", 3000, vehicle));
            }
            StopDuringUncommittedWrite(path, interrupted);
            using (var store = new ExpansionStore(path))
            {
                store.RecoverAfterDisconnect();
                Equal("ambiguous", store.AcknowledgeDebit(interrupted, 3000, 1000, "test"));
                Equal(false, store.ClaimDispatch(interrupted));
                Equal("reconcile-first", store.PreparePurchase(other, profile, binding, 1, 3, "test-car", 3, 2000, "cash", 3000));
            }
            using (var database = new Sqlite(path))
            using (var state = database.Prepare("SELECT balance_after IS NULL FROM purchases WHERE id=?1;"))
            {
                Equal(true, state.Bind(1, interrupted.ToString("N")).Next());
                Equal(1L, state.Number(0));
            }
            using (var store = new ExpansionStore(path))
            {
                Guid second = Guid.NewGuid(), secondBinding = Guid.NewGuid(), vehiclePurchase = Guid.NewGuid();
                store.RegisterProfile(second, secondBinding, "test");
                Equal(true, store.ConfirmProfile(second, secondBinding, 0));
                store.RefreshMarketListing("used-car", "vehicle", 2000, 1700);
                Equal("vehicle-unavailable", store.PreparePurchase(vehiclePurchase, second, secondBinding, 0, 3,
                    "used-car", 1, 1800, "cash", 3000));
                Equal("prepared", store.PreparePurchase(vehiclePurchase, second, secondBinding, 0, 3,
                    "used-car", 1, 1800, "cash", 3000, vehicle));
                Equal(true, store.ClaimDispatch(vehiclePurchase));
                Equal("committed", store.AcknowledgeDebit(vehiclePurchase, 3000, 1200, "test"));
                var owned = store.ReadVehicle(second, 3, "used-car");
                Equal(vehicle.Model, owned.Model);
                Equal(vehicle.Plate, owned.Plate);
                Equal(vehicle.ModItemsText(), owned.ModItemsText());
                Guid bayPurchase = Guid.NewGuid();
                store.RefreshMarketListing("vice-beach-bay", "property", 1000, 900);
                Equal("prepared", store.PreparePurchase(bayPurchase, second, secondBinding, 1, 3, "vice-beach-bay", 1, 1000, "cash", 2200));
                Equal(true, store.ClaimDispatch(bayPurchase));
                Equal("committed", store.AcknowledgeDebit(bayPurchase, 2200, 1200, "test"));
                owned.State = 4;
                owned.Data[0] = 1452.65;
                owned.Data[1] = 1223.62;
                owned.Data[2] = 2.9;
                owned.Data[3] = 1.65;
                store.SaveOwnedVehicle(second, 3, owned);
                Equal(4, store.ReadVehicle(second, 3, "used-car").State);
                owned.State = 1;
                store.SaveOwnedVehicle(second, 3, owned);
                Equal(4, store.ReadVehicle(second, 3, "used-car").State);
                Equal(false, store.PrepareResale(Guid.NewGuid(), second, secondBinding, 2, 3, "vice-beach-bay", 500, 1200));
                owned.State = 2;
                owned.Data[0] += 12;
                store.SaveOwnedVehicle(second, 3, owned);
                Equal(2, store.ReadVehicle(second, 3, "used-car").State);
                owned.Plate = null;
                owned.ModItems = null;
                owned.State = 3;
                store.SaveOwnedVehicle(second, 3, owned);
                Equal(vehicle.Plate, store.ReadVehicle(second, 3, "used-car").Plate);
                owned.State = 1;
                store.SaveOwnedVehicle(second, 3, owned);
                Equal(3, store.ReadVehicle(second, 3, "used-car").State);

                Guid propertyPurchase = Guid.NewGuid(), sale = Guid.NewGuid();
                store.RefreshMarketListing("second-apt", "property", 1000, 900);
                Equal("prepared", store.PreparePurchase(propertyPurchase, second, secondBinding, 2, 3,
                    "second-apt", 1, 1000, "cash", 1200));
                Equal(true, store.ClaimDispatch(propertyPurchase));
                Equal("committed", store.AcknowledgeDebit(propertyPurchase, 1200, 200, "test"));
                Equal(false, store.PrepareResale(sale, second, secondBinding, 2, 3, "second-apt", 500, 200));
                Equal(false, store.PrepareResale(sale, second, secondBinding, 3, 3, "second-apt", 501, 200));
                Equal(false, store.PrepareResale(sale, second, secondBinding, 3, 3, "used-car", 900, 200));
                Equal(true, store.PrepareResale(sale, second, secondBinding, 3, 3, "second-apt", 500, 200));
                Equal(true, store.ClaimResale(sale));
                Equal(false, store.ClaimResale(sale));
                Equal("committed", store.AcknowledgeResale(sale, 200, 700, "test"));
                Equal("committed", store.AcknowledgeResale(sale, 200, 700, "test"));
                Equal(false, store.ConfirmProfile(second, secondBinding, 3));
                Equal(true, store.ConfirmProfile(second, secondBinding, 4));
                Equal(false, store.PrepareResale(Guid.NewGuid(), second, secondBinding, 4, 3, "second-apt", 500, 700));

                Equal(1, store.SocialAction(second, 3, 1000, 1));
                Equal(5, store.SocialAction(second, 3, 1000, 1));
                Equal(5, store.SocialAction(second, 3, 1000, 5));
                Equal(2, store.SocialAction(second, 3, 1000, 2));
                Equal(5, store.SocialAction(second, 3, 1000, 2));
                Equal(3, store.SocialAction(second, 3, 1001, 3));
                Equal(3, store.ReadContact(second, 3).Affinity);
                Equal(0, store.ReadContact(second, 2).Affinity);

                Guid third = Guid.NewGuid(), thirdBinding = Guid.NewGuid(), homePurchase = Guid.NewGuid();
                store.RegisterProfile(third, thirdBinding, "test");
                Equal(true, store.ConfirmProfile(third, thirdBinding, 0));
                store.RefreshMarketListing("key-lento-trailer", "property", 1000, 900);
                Equal("prepared", store.PreparePurchase(homePurchase, third, thirdBinding, 0, 3,
                    "key-lento-trailer", 1, 1000, "cash", 1200));
                Equal(true, store.ClaimDispatch(homePurchase));
                Equal("committed", store.AcknowledgeDebit(homePurchase, 1200, 200, "test"));
                Equal(1, store.SocialAction(third, 3, 1000, 1));
                Equal(7, store.SocialAction(third, 3, 1000, 5));
                Equal(2, store.ReadContact(third, 3).MeetingState);
                Equal(false, store.PrepareResale(Guid.NewGuid(), third, thirdBinding, 1, 3, "key-lento-trailer", 500, 200));
                Equal(3, store.SocialAction(third, 3, 1001, 3));
                Equal(0, store.ReadContact(third, 3).MeetingState);

                Guid estates = Guid.NewGuid(), estatesBinding = Guid.NewGuid(), estateCar = Guid.NewGuid();
                store.RegisterProfile(estates, estatesBinding, "test");
                Equal(true, store.ConfirmProfile(estates, estatesBinding, 0));
                store.RefreshMarketListing("estate-car", "vehicle", 1500, 1300);
                Equal("prepared", store.PreparePurchase(estateCar, estates, estatesBinding, 0, 3,
                    "estate-car", 1, 1500, "cash", 60000, vehicle));
                Equal(true, store.ClaimDispatch(estateCar));
                Equal("committed", store.AcknowledgeDebit(estateCar, 60000, 58500, "test"));
                Guid capri = Guid.NewGuid(), casanova = Guid.NewGuid();
                store.RefreshMarketListing("capri-estate", "property", 18500, 16000);
                store.RefreshMarketListing("rialto-estate", "property", 19500, 17000);
                Equal("prepared", store.PreparePurchase(capri, estates, estatesBinding, 1, 3,
                    "capri-estate", 1, 18500, "cash", 58500));
                Equal(true, store.ClaimDispatch(capri));
                Equal("committed", store.AcknowledgeDebit(capri, 58500, 40000, "test"));
                Equal("prepared", store.PreparePurchase(casanova, estates, estatesBinding, 2, 3,
                    "rialto-estate", 1, 19500, "cash", 40000));
                Equal(true, store.ClaimDispatch(casanova));
                Equal("committed", store.AcknowledgeDebit(casanova, 40000, 20500, "test"));
                var villaCar = store.ReadVehicle(estates, 3, "estate-car");
                villaCar.State = 5;
                villaCar.Data[0] = -7439.50;
                villaCar.Data[1] = 425.65;
                villaCar.Data[2] = 2.84;
                store.SaveOwnedVehicle(estates, 3, villaCar);
                Equal(5, store.ReadVehicle(estates, 3, "estate-car").State);
                Equal(false, store.PrepareResale(Guid.NewGuid(), estates, estatesBinding, 3, 3,
                    "capri-estate", 9250, 20500));
                villaCar.State = 2;
                store.SaveOwnedVehicle(estates, 3, villaCar);
                Equal(2, store.ReadVehicle(estates, 3, "estate-car").State);
                Equal(false, store.PrepareResale(Guid.NewGuid(), estates, estatesBinding, 3, 3,
                    "capri-estate", 9250, 20500));
                villaCar.State = 6;
                villaCar.Data[0] = 808.95;
                villaCar.Data[1] = 1388.50;
                villaCar.Data[2] = 2.88;
                store.SaveOwnedVehicle(estates, 3, villaCar);
                Equal(6, store.ReadVehicle(estates, 3, "estate-car").State);
                Equal(false, store.PrepareResale(Guid.NewGuid(), estates, estatesBinding, 3, 3,
                    "rialto-estate", 9750, 20500));
                var capriResale = Guid.NewGuid();
                Equal(true, store.PrepareResale(capriResale, estates, estatesBinding, 3, 3, "capri-estate", 9250, 20500));
                Equal(true, store.ClaimResale(capriResale));
                Equal("committed", store.AcknowledgeResale(capriResale, 20500, 29750, "test"));
                villaCar.State = 5;
                villaCar.Data[0] = -7439.50;
                villaCar.Data[1] = 425.65;
                villaCar.Data[2] = 2.84;
                store.SaveOwnedVehicle(estates, 3, villaCar);
                Equal(1, store.ReadVehicle(estates, 3, "estate-car").State);
            }
            Console.WriteLine("Journal smoke passed: debit, resale, two estate purchases and garage moves, stale quotes, interrupted writer, vehicle history and contact identity.");
        }

        private static void StopDuringUncommittedWrite(string database, Guid operation)
        {
            var start = new ProcessStartInfo
            {
                FileName = typeof(JournalSmoke).Assembly.Location,
                Arguments = "interrupt \"" + database + "\" " + operation.ToString("N"),
                UseShellExecute = false,
                RedirectStandardOutput = true,
                CreateNoWindow = true,
            };
            using (var child = Process.Start(start))
            {
                try
                {
                    Task<string> line = child.StandardOutput.ReadLineAsync();
                    Equal(true, line.Wait(5000));
                    Equal("ready", line.Result);
                }
                finally
                {
                    if (!child.HasExited) child.Kill();
                    if (!child.WaitForExit(5000)) throw new TimeoutException("Test writer did not terminate");
                }
            }
        }
    }
}
