#nullable enable

using System;
using System.Collections.Generic;
using Godot.Collections;

namespace Godot
{
    /// <summary>The kind of the setter and getter that a column of a <see cref="DataTableRowAttribute"/> class uses.</summary>
    [System.Diagnostics.CodeAnalysis.SuppressMessage("Naming", "CA1720:Identifiers should not contain type names", Justification = "Names mirror Variant.Type INT and FLOAT.")]
    public enum DataTableRowKind
    {
        /// <summary>Integer members: <see cref="IDataTableRow{TSelf}.SetRowInt"/>.</summary>
        Int,
        /// <summary>Float members: <see cref="IDataTableRow{TSelf}.SetRowFloat"/>.</summary>
        Float,
        /// <summary>Bool members: <see cref="IDataTableRow{TSelf}.SetRowBool"/>.</summary>
        Bool,
        /// <summary>String members and enums (by name): <see cref="IDataTableRow{TSelf}.SetRowText"/>.</summary>
        Text,
    }

    /// <summary>One column of a <see cref="DataTableRowAttribute"/> class: the file name and the kind. The slot is the index in <see cref="IDataTableRow{TSelf}.RowColumns"/>.</summary>
    public readonly struct DataTableRowSlot
    {
        /// <summary>The name of the column in the file.</summary>
        public string Name { get; }

        /// <summary>The kind of the setter and getter.</summary>
        public DataTableRowKind Kind { get; }

        /// <summary>Creates a slot. Called by the generated code.</summary>
        public DataTableRowSlot(string name, DataTableRowKind kind)
        {
            Name = name;
            Kind = kind;
        }
    }

    /// <summary>
    /// Implemented by the source generator for a class with <see cref="DataTableRowAttribute"/>. Do not implement it
    /// by hand. Static abstract members and one switch per kind: no reflection and no delegates.
    /// </summary>
    public interface IDataTableRow<TSelf> where TSelf : IDataTableRow<TSelf>
    {
        /// <summary>The columns, in slot order.</summary>
        public abstract static DataTableRowSlot[] RowColumns { get; }

        /// <summary>The key column from <see cref="DataTableRowAttribute.KeyColumn"/>, or an empty string.</summary>
        public abstract static string RowKeyColumn { get; }

        /// <summary>Sets the integer member of <paramref name="slot"/>.</summary>
        public void SetRowInt(int slot, long value);

        /// <summary>Sets the float member of <paramref name="slot"/>.</summary>
        public void SetRowFloat(int slot, double value);

        /// <summary>Sets the bool member of <paramref name="slot"/>.</summary>
        public void SetRowBool(int slot, bool value);

        /// <summary>Sets the string or enum member of <paramref name="slot"/>; an enum takes a member name (ignoring case) or a number.</summary>
        public void SetRowText(int slot, string value);

        /// <summary>Gets the integer member of <paramref name="slot"/>.</summary>
        public long GetRowInt(int slot);

        /// <summary>Gets the float member of <paramref name="slot"/>.</summary>
        public double GetRowFloat(int slot);

        /// <summary>Gets the bool member of <paramref name="slot"/>.</summary>
        public bool GetRowBool(int slot);

        /// <summary>Gets the string member of <paramref name="slot"/>; an enum gives its member name.</summary>
        public string GetRowText(int slot);
    }

    /// <summary>
    /// Reads and writes the rows of a <see cref="DataTable"/> file as objects of a <see cref="DataTableRowAttribute"/>
    /// class. <see cref="Open{T}"/> gives a <see cref="DataTableRows{T}"/> that reads page by page.
    /// </summary>
    public static class DataTableRows
    {
        private const int SaveChunk = 1024;

        internal static Variant.Type TypeOf(DataTableRowKind kind) => kind switch
        {
            DataTableRowKind.Int => Variant.Type.Int,
            DataTableRowKind.Float => Variant.Type.Float,
            DataTableRowKind.Bool => Variant.Type.Bool,
            _ => Variant.Type.String,
        };

        /// <summary>
        /// Opens the file at <paramref name="path"/> and reads it into typed columns. Read the rows with
        /// <see cref="DataTableRows{T}.ReadPage"/> or look one up with <see cref="DataTableRows{T}.GetByKey"/>.
        /// Returns <see langword="null"/> if the file does not read.
        /// </summary>
        public static DataTableRows<T>? Open<T>(string path, SerializerOptions? options = null)
            where T : IDataTableRow<T>, new()
        {
            DataTable? table = DataTable.LoadTable(path, null, options);
            return table is null ? null : new DataTableRows<T>(table);
        }

        /// <summary>Reads all rows of the file at <paramref name="path"/>. Returns <see langword="null"/> if the file does not read.</summary>
        public static List<T>? LoadAll<T>(string path, SerializerOptions? options = null)
            where T : IDataTableRow<T>, new()
        {
            using DataTableRows<T>? rows = Open<T>(path, options);
            if (rows is null)
            {
                return null;
            }
            foreach (string warning in rows.Warnings)
            {
                GD.PushWarning(warning);
            }
            return rows.ReadPage(rows.RowCount);
        }

        /// <summary>Reads all rows of the file at <paramref name="path"/> into an array. Returns <see langword="null"/> if the file does not read.</summary>
        public static T[]? LoadArray<T>(string path, SerializerOptions? options = null)
            where T : IDataTableRow<T>, new()
        {
            return LoadAll<T>(path, options)?.ToArray();
        }

        /// <summary>
        /// Writes <paramref name="items"/> to the file at <paramref name="path"/>, in the format of its extension:
        /// one column per member, an enum as its member name.
        /// </summary>
        public static Error SaveAll<T>(IEnumerable<T> items, string path, SerializerOptions? options = null)
            where T : IDataTableRow<T>, new()
        {
            DataTableRowSlot[] slots = T.RowColumns;
            using var table = new DataTable { RowName = typeof(T).Name };
            foreach (DataTableRowSlot slot in slots)
            {
                table.AddColumn(slot.Name, TypeOf(slot.Kind));
            }
            // One dictionary per row, disposed after Add, in chunks: the memory stays at one chunk. With
            // DataTable.set_column_values (#590) this becomes one packed array per column.
            var records = new Array<Dictionary>();
            foreach (T item in items)
            {
                var record = new Dictionary();
                for (int slot = 0; slot < slots.Length; slot++)
                {
                    record[slots[slot].Name] = slots[slot].Kind switch
                    {
                        DataTableRowKind.Int => item.GetRowInt(slot),
                        DataTableRowKind.Float => item.GetRowFloat(slot),
                        DataTableRowKind.Bool => item.GetRowBool(slot),
                        _ => item.GetRowText(slot),
                    };
                }
                records.Add(record);
                record.Dispose();
                if (records.Count == SaveChunk)
                {
                    table.AddRows(records);
                    records = new Array<Dictionary>();
                }
            }
            table.AddRows(records);
            return table.Save(path, options);
        }
    }

    /// <summary>
    /// Loads a data file (JSON, CSV, INI, XML, YAML, TOML, .gdtable, SQLite, by extension) into objects of your own
    /// class <typeparamref name="T"/> and saves them back. The class has <see cref="DataTableRowAttribute"/>; a
    /// source generator writes the code that sets its members (no reflection, no delegates: safe for AOT and iOS).
    /// The file is read by the engine into typed columns; <typeparamref name="T"/> is built from one array per
    /// column, so loading has one interop call per column, not per cell or row (saving builds one dictionary per
    /// row). <see cref="DataTableRows.Open{T}"/> reads the whole file into memory. A column that is missing in the
    /// file keeps the value of the constructor; a file column without a member is ignored; an absent cell or a cell that does
    /// not convert to the type of the member gives the default of that type (not the value of the constructor).
    /// The engine converts a column to the type of its member in place; cells that do not convert (text in an
    /// integer column, a float with a fraction in an integer column) give the default of the type. Each column
    /// with such cells adds one entry to <see cref="Warnings"/>
    /// (<see cref="DataTableRows.LoadAll{T}"/> and <see cref="DataTableRows.LoadArray{T}"/> print them with
    /// <see cref="GD.PushWarning(string)"/>).
    /// </summary>
    /// <example>
    /// <code>
    /// [DataTableRow(KeyColumn = nameof(Id))]
    /// public partial class Item { public long Id; public string Name = ""; public ItemType Type; }
    /// List&lt;Item&gt; items = DataTableRows.LoadAll&lt;Item&gt;("user://items.csv");
    /// DataTableRows.SaveAll(items, "user://items.json");
    /// </code>
    /// </example>
    public sealed class DataTableRows<T> : IDisposable where T : IDataTableRow<T>, new()
    {
        private DataTable? _table;
        // The column arrays by slot, in the array of the kind of the slot; null without a column in the file.
        private readonly DataTableRowKind[] _kinds;
        private readonly long[]?[] _ints;
        private readonly double[]?[] _floats;
        private readonly byte[]?[] _bools;
        private readonly string[]?[] _texts;
        private int _position;
        private bool _hasKey;

        /// <summary>One entry per column with cells that do not convert to the type of its member; those cells give the default of the type.</summary>
        public IReadOnlyList<string> Warnings => _warnings;

        private readonly List<string> _warnings = new();

        /// <summary>The number of rows of the file.</summary>
        public int RowCount { get; }

        /// <summary>The index of the next row that <see cref="ReadPage"/> reads.</summary>
        public int Position
        {
            get => _position;
            set => _position = Math.Clamp(value, 0, RowCount);
        }

        /// <summary><see langword="true"/> if all rows are read.</summary>
        public bool IsEof => _position >= RowCount;

        internal DataTableRows(DataTable table)
        {
            _table = table;
            DataTableRowSlot[] slots = T.RowColumns;
            _kinds = new DataTableRowKind[slots.Length];
            _ints = new long[]?[slots.Length];
            _floats = new double[]?[slots.Length];
            _bools = new byte[]?[slots.Length];
            _texts = new string[]?[slots.Length];
            RowCount = table.GetRowCount();
            int count = table.GetColumnCount();
            var byName = new System.Collections.Generic.Dictionary<string, int>(count, StringComparer.OrdinalIgnoreCase);
            for (int i = 0; i < count; i++)
            {
                byName.TryAdd(table.GetColumnName(i).ToString(), i);
            }
            for (int slot = 0; slot < slots.Length; slot++)
            {
                if (!byName.TryGetValue(slots[slot].Name, out int column))
                {
                    continue;
                }
                Variant.Type type = DataTableRows.TypeOf(slots[slot].Kind);
                Variant.Type fileType = table.GetColumnType(column);
                if (fileType != type)
                {
                    // The table is private to this object, so it is converted in place.
                    DataTableValidation? validation = table.SetColumnType(column, type);
                    if (validation is not null && !validation.IsValid())
                    {
                        _warnings.Add($"{typeof(T).Name}.{slots[slot].Name}: {validation.GetIssueCount()} cells do not convert to {type} and give the default of the type (a float column into an integer member converts only whole numbers).");
                    }
                }
                // One interop call per column.
                Variant values = table.GetColumnValues(column);
                _kinds[slot] = slots[slot].Kind;
                switch (slots[slot].Kind)
                {
                    case DataTableRowKind.Int:
                        _ints[slot] = values.AsInt64Array();
                        break;
                    case DataTableRowKind.Float:
                        _floats[slot] = values.AsFloat64Array();
                        break;
                    case DataTableRowKind.Bool:
                        _bools[slot] = values.AsByteArray();
                        break;
                    default:
                        _texts[slot] = values.AsStringArray();
                        break;
                }
            }
            // The key column, under the name the file has (columns match ignoring case).
            if (T.RowKeyColumn.Length != 0 && byName.TryGetValue(T.RowKeyColumn, out int keyColumn))
            {
                table.SetKeyColumn(table.GetColumnName(keyColumn));
                _hasKey = true;
            }
        }

        /// <summary>Creates the objects of the next <paramref name="count"/> rows (fewer at the end of the file) and moves <see cref="Position"/>.</summary>
        public List<T> ReadPage(int count)
        {
            int start = _position;
            int end = (int)Math.Min((long)start + Math.Max(count, 0), RowCount);
            var page = new List<T>(end - start);
            for (int row = start; row < end; row++)
            {
                page.Add(Build(row));
            }
            _position = end;
            return page;
        }

        /// <summary>
        /// The object of the row with the key <paramref name="key"/> (<see cref="DataTableRowAttribute.KeyColumn"/>),
        /// or <see langword="default"/> if there is none. The first row of a repeated key wins. Throws
        /// <see cref="InvalidOperationException"/> if the class has no KeyColumn or the file has no such column,
        /// and <see cref="ObjectDisposedException"/> after <see cref="Dispose"/>.
        /// </summary>
        public T? GetByKey(Variant key)
        {
            ObjectDisposedException.ThrowIf(_table is null, this);
            if (!_hasKey)
            {
                throw new InvalidOperationException($"{typeof(T).Name} has no KeyColumn, or the file has no such column.");
            }
            int row = _table.FindRow(key);
            return row < 0 ? default : Build(row);
        }

        private T Build(int row)
        {
            var item = new T();
            for (int slot = 0; slot < _kinds.Length; slot++)
            {
                switch (_kinds[slot])
                {
                    case DataTableRowKind.Int:
                        if (_ints[slot] is { } ints)
                            item.SetRowInt(slot, ints[row]);
                        break;
                    case DataTableRowKind.Float:
                        if (_floats[slot] is { } floats)
                            item.SetRowFloat(slot, floats[row]);
                        break;
                    case DataTableRowKind.Bool:
                        if (_bools[slot] is { } bools)
                            item.SetRowBool(slot, bools[row] != 0);
                        break;
                    default:
                        if (_texts[slot] is { } texts)
                            item.SetRowText(slot, texts[row]);
                        break;
                }
            }
            return item;
        }

        /// <summary>Frees the table of the file.</summary>
        public void Dispose()
        {
            _table?.Dispose();
            _table = null;
        }
    }
}
