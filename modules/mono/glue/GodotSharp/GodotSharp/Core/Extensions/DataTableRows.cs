#nullable enable

using System;
using System.Collections.Generic;
using Godot.Collections;

namespace Godot
{
    /// <summary>The kind of the setter and getter that a column of a <see cref="DataTableRowAttribute"/> class uses.</summary>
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
    /// Loads a data file (JSON, CSV, INI, XML, YAML, TOML, .gdtable, SQLite, by extension) into objects of your own
    /// class <typeparamref name="T"/> and saves them back. The class has <see cref="DataTableRowAttribute"/>; a
    /// source generator writes the code that sets its members (no reflection, no delegates: safe for AOT and iOS).
    /// The file is read by the engine into typed columns; <typeparamref name="T"/> is built from one array per
    /// column, so there is no interop call per cell or per row. A column that is missing in the file keeps the
    /// value of the constructor; a file column without a member is ignored; an absent cell gives the default of its type.
    /// </summary>
    /// <example>
    /// <code>
    /// [DataTableRow(KeyColumn = nameof(Id))]
    /// public partial class Item { public long Id; public string Name = ""; public ItemType Type; }
    /// List&lt;Item&gt; items = DataTableRows&lt;Item&gt;.LoadAll("user://items.csv");
    /// DataTableRows&lt;Item&gt;.SaveAll(items, "user://items.json");
    /// </code>
    /// </example>
    public sealed class DataTableRows<T> : IDisposable where T : IDataTableRow<T>, new()
    {
        private const int SaveChunk = 1024;

        private DataTable? _table;
        // The column arrays by slot: long[], double[], byte[] or string[]; null without a column in the file.
        private readonly object?[] _data;
        private int _position;
        private bool _hasKey;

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

        private static Variant.Type TypeOf(DataTableRowKind kind) => kind switch
        {
            DataTableRowKind.Int => Variant.Type.Int,
            DataTableRowKind.Float => Variant.Type.Float,
            DataTableRowKind.Bool => Variant.Type.Bool,
            _ => Variant.Type.String,
        };

        private DataTableRows(DataTable table)
        {
            _table = table;
            DataTableRowSlot[] slots = T.RowColumns;
            _data = new object?[slots.Length];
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
                Variant.Type type = TypeOf(slots[slot].Kind);
                if (table.GetColumnType(column) != type)
                {
                    DataTableValidation? validation = table.SetColumnType(column, type);
                    if (validation is not null && !validation.IsValid())
                    {
                        GD.PushWarning($"{typeof(T).Name}.{slots[slot].Name}: {validation.GetIssueCount()} cells do not convert to {type} and keep the default.");
                    }
                }
                // One interop call per column.
                Variant values = table.GetColumnValues(column);
                _data[slot] = slots[slot].Kind switch
                {
                    DataTableRowKind.Int => values.AsInt64Array(),
                    DataTableRowKind.Float => values.AsFloat64Array(),
                    DataTableRowKind.Bool => values.AsByteArray(),
                    _ => (object)values.AsStringArray(),
                };
            }
            // The key column, under the name the file has (columns match ignoring case).
            if (T.RowKeyColumn.Length != 0 && byName.TryGetValue(T.RowKeyColumn, out int keyColumn))
            {
                table.SetKeyColumn(table.GetColumnName(keyColumn));
                _hasKey = true;
            }
        }

        /// <summary>
        /// Opens the file at <paramref name="path"/> and reads it into typed columns. Read the rows with
        /// <see cref="ReadPage"/> or look one up with <see cref="GetByKey"/>. Returns <see langword="null"/> if the
        /// file does not read.
        /// </summary>
        public static DataTableRows<T>? Open(string path, SerializerOptions? options = null)
        {
            DataTable? table = DataTable.LoadTable(path, null, options);
            return table is null ? null : new DataTableRows<T>(table);
        }

        /// <summary>Reads all rows of the file at <paramref name="path"/>. Returns <see langword="null"/> if the file does not read.</summary>
        public static List<T>? LoadAll(string path, SerializerOptions? options = null)
        {
            using DataTableRows<T>? rows = Open(path, options);
            return rows?.ReadPage(rows.RowCount);
        }

        /// <summary>Reads all rows of the file at <paramref name="path"/> into an array. Returns <see langword="null"/> if the file does not read.</summary>
        public static T[]? LoadArray(string path, SerializerOptions? options = null)
        {
            return LoadAll(path, options)?.ToArray();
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
        /// or <see langword="default"/> if there is none. The first row of a repeated key wins.
        /// </summary>
        public T? GetByKey(Variant key)
        {
            if (_table is null || !_hasKey)
            {
                GD.PushError($"{typeof(T).Name} has no KeyColumn, or the file has no such column.");
                return default;
            }
            int row = _table.FindRow(key);
            return row < 0 ? default : Build(row);
        }

        private T Build(int row)
        {
            var item = new T();
            for (int slot = 0; slot < _data.Length; slot++)
            {
                switch (_data[slot])
                {
                    case long[] ints:
                        item.SetRowInt(slot, ints[row]);
                        break;
                    case double[] floats:
                        item.SetRowFloat(slot, floats[row]);
                        break;
                    case byte[] bools:
                        item.SetRowBool(slot, bools[row] != 0);
                        break;
                    case string[] texts:
                        item.SetRowText(slot, texts[row]);
                        break;
                }
            }
            return item;
        }

        /// <summary>
        /// Writes <paramref name="items"/> to the file at <paramref name="path"/>, in the format of its extension:
        /// one column per member, an enum as its member name.
        /// </summary>
        public static Error SaveAll(IEnumerable<T> items, string path, SerializerOptions? options = null)
        {
            DataTableRowSlot[] slots = T.RowColumns;
            using var table = new DataTable { RowName = typeof(T).Name };
            foreach (DataTableRowSlot slot in slots)
            {
                table.AddColumn(slot.Name, TypeOf(slot.Kind));
            }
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
                if (records.Count == SaveChunk)
                {
                    table.AddRows(records);
                    records = new Array<Dictionary>();
                }
            }
            table.AddRows(records);
            return table.Save(path, options);
        }

        /// <summary>Frees the table of the file.</summary>
        public void Dispose()
        {
            _table?.Dispose();
            _table = null;
        }
    }
}
