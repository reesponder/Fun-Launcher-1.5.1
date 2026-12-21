using System;
using System.Runtime.InteropServices;
using System.Text;

namespace DoorBreachExpansion
{
    internal sealed class Sqlite : IDisposable
    {
        private IntPtr db;
        internal const int Row = 100;
        internal const int Done = 101;

        internal Sqlite(string path)
        {
            int rc = sqlite3_open_v2(Utf8(path), out db, 0x00010006, IntPtr.Zero);
            if (rc != 0)
            {
                string error = db == IntPtr.Zero ? "Cannot allocate SQLite connection" : ReadUtf8(sqlite3_errmsg(db));
                Dispose();
                throw new InvalidOperationException(error);
            }
            try
            {
                Check(sqlite3_busy_timeout(db, 1000));
                Exec("PRAGMA foreign_keys=ON; PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL;");
            }
            catch { Dispose(); throw; }
        }

        internal static byte[] Utf8(string value) { return Encoding.UTF8.GetBytes(value + "\0"); }

        private static string ReadUtf8(IntPtr ptr)
        {
            if (ptr == IntPtr.Zero) return null;
            int n = 0;
            while (Marshal.ReadByte(ptr, n) != 0) ++n;
            var bytes = new byte[n];
            Marshal.Copy(ptr, bytes, 0, n);
            return Encoding.UTF8.GetString(bytes);
        }

        private void Check(int rc)
        {
            if (rc != 0) throw new InvalidOperationException("SQLite " + rc + " — " + ReadUtf8(sqlite3_errmsg(db)));
        }

        internal void Exec(string sql) { Check(sqlite3_exec(db, Utf8(sql), IntPtr.Zero, IntPtr.Zero, IntPtr.Zero)); }

        internal Statement Prepare(string sql)
        {
            IntPtr statement;
            Check(sqlite3_prepare_v2(db, Utf8(sql), -1, out statement, IntPtr.Zero));
            return new Statement(this, statement);
        }

        internal int Changes { get { return sqlite3_changes(db); } }

        public void Dispose()
        {
            if (db == IntPtr.Zero) return;
            sqlite3_close_v2(db);
            db = IntPtr.Zero;
        }

        internal sealed class Statement : IDisposable
        {
            private readonly Sqlite owner;
            private IntPtr statement;

            internal Statement(Sqlite owner, IntPtr statement) { this.owner = owner; this.statement = statement; }

            internal Statement Bind(int index, string value)
            {
                if (value == null)
                {
                    owner.Check(sqlite3_bind_null(statement, index));
                    return this;
                }
                var bytes = Utf8(value);
                owner.Check(sqlite3_bind_text(statement, index, bytes, bytes.Length - 1, new IntPtr(-1)));
                return this;
            }

            internal Statement Bind(int index, long value)
            {
                owner.Check(sqlite3_bind_int64(statement, index, value));
                return this;
            }

            internal Statement Real(int index, double? value)
            {
                owner.Check(value.HasValue ? sqlite3_bind_double(statement, index, value.Value) :
                    sqlite3_bind_null(statement, index));
                return this;
            }

            internal bool Next()
            {
                int rc = sqlite3_step(statement);
                if (rc == Row) return true;
                if (rc == Done) return false;
                owner.Check(rc);
                return false;
            }

            internal void Execute()
            {
                if (Next()) throw new InvalidOperationException("Expected a write statement");
            }

            internal long Number(int column) { return sqlite3_column_int64(statement, column); }
            internal double? ReadReal(int column) { return sqlite3_column_type(statement, column) == 5 ?
                (double?)null : sqlite3_column_double(statement, column); }
            internal string Text(int column) { return ReadUtf8(sqlite3_column_text(statement, column)); }
            internal string OptionalText(int column) { return sqlite3_column_type(statement, column) == 5 ? null : Text(column); }

            public void Dispose()
            {
                if (statement == IntPtr.Zero) return;
                sqlite3_finalize(statement);
                statement = IntPtr.Zero;
            }
        }

        private const string Library = "winsqlite3.dll";
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_open_v2(byte[] path, out IntPtr db, int flags, IntPtr vfs);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_close_v2(IntPtr db);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_busy_timeout(IntPtr db, int ms);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr sqlite3_errmsg(IntPtr db);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_exec(IntPtr db, byte[] sql, IntPtr callback, IntPtr arg, IntPtr error);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_prepare_v2(IntPtr db, byte[] sql, int count, out IntPtr statement, IntPtr tail);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_bind_text(IntPtr statement, int index, byte[] value, int length, IntPtr destroy);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_bind_int64(IntPtr statement, int index, long value);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_bind_double(IntPtr statement, int index, double value);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_bind_null(IntPtr statement, int index);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern double sqlite3_column_double(IntPtr statement, int index);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_column_type(IntPtr statement, int index);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_step(IntPtr statement);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_finalize(IntPtr statement);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern int sqlite3_changes(IntPtr db);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern IntPtr sqlite3_column_text(IntPtr statement, int index);
        [DllImport(Library, CallingConvention = CallingConvention.Cdecl)]
        private static extern long sqlite3_column_int64(IntPtr statement, int index);
    }
}
