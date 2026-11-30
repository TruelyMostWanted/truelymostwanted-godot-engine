#nullable enable

using System;
using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;
using System.Reflection;
using Godot.Collections;

namespace Godot
{
    /// <summary>
    /// Moves plain C# objects in and out of a <see cref="DataTable"/> and data files. The columns are the public
    /// instance properties with a public getter and setter, in declaration order, whose type is a Godot Variant type
    /// (numbers, <see langword="bool"/>, <see langword="string"/>, enums, Godot structs, Godot collections, ...);
    /// other properties are skipped with a warning (<see cref="Nullable{T}"/> of a Variant type is supported,
    /// <see langword="null"/> is an absent cell). Uses reflection and generic instantiation: not for trimmed or AOT builds
    /// without the type being preserved; a class without a supported property throws <see cref="InvalidOperationException"/>.
    /// </summary>
    /// <example>
    /// <code>
    /// public class Item { public string Name { get; set; } = ""; public int Price { get; set; } }
    /// var items = new List&lt;Item&gt; { new() { Name = "Sword", Price = 12 } };
    /// items.SaveList("user://items.csv");
    /// List&lt;Item&gt; loaded = DataTableExtensions.LoadList&lt;Item&gt;("user://items.csv");
    /// </code>
    /// </example>
    public static class DataTableExtensions
    {
        private abstract class Member
        {
            public string Name = "";
            public Variant.Type Type;

            public abstract Variant Get(object item);

            public abstract void Set(object item, Variant value);
        }

        private sealed class Member<TOwner, [MustBeVariant] TValue> : Member where TOwner : class
        {
            private readonly Func<TOwner, TValue> _getter;
            private readonly Action<TOwner, TValue> _setter;

            public Member(PropertyInfo property, Variant.Type type)
            {
                Name = property.Name;
                Type = type;
                _getter = property.GetMethod!.CreateDelegate<Func<TOwner, TValue>>();
                _setter = property.SetMethod!.CreateDelegate<Action<TOwner, TValue>>();
            }

            public override Variant Get(object item) => Variant.From(_getter((TOwner)item));

            public override void Set(object item, Variant value) => _setter((TOwner)item, value.As<TValue>());
        }

        private sealed class NullableMember<TOwner, [MustBeVariant] TValue> : Member where TOwner : class where TValue : struct
        {
            private readonly Func<TOwner, TValue?> _getter;
            private readonly Action<TOwner, TValue?> _setter;

            public NullableMember(PropertyInfo property, Variant.Type type)
            {
                Name = property.Name;
                Type = type;
                _getter = property.GetMethod!.CreateDelegate<Func<TOwner, TValue?>>();
                _setter = property.SetMethod!.CreateDelegate<Action<TOwner, TValue?>>();
            }

            public override Variant Get(object item) => _getter((TOwner)item) is { } value ? Variant.From(value) : default;

            public override void Set(object item, Variant value) => _setter((TOwner)item, value.As<TValue>());
        }

        private static class Members<[DynamicallyAccessedMembers(DynamicallyAccessedMemberTypes.PublicProperties | DynamicallyAccessedMemberTypes.PublicParameterlessConstructor)] T> where T : class
        {
            public static readonly Member[] All = Build();

            private static Member[] Build()
            {
                var members = new List<Member>();
                foreach (PropertyInfo property in typeof(T).GetProperties(BindingFlags.Public | BindingFlags.Instance))
                {
                    if (property.GetIndexParameters().Length != 0 ||
                        property.GetMethod is not { IsPublic: true } || property.SetMethod is not { IsPublic: true })
                    {
                        continue;
                    }
                    Type? underlying = Nullable.GetUnderlyingType(property.PropertyType);
                    Type valueType = underlying ?? property.PropertyType;
                    Variant.Type type = GD.TypeToVariantType(valueType);
                    if (type == Variant.Type.Nil && valueType != typeof(Variant))
                    {
                        GD.PushWarning($"{typeof(T).Name}.{property.Name} is not a Variant type and is not a column.");
                        continue;
                    }
                    Type member = (underlying is null ? typeof(Member<,>) : typeof(NullableMember<,>)).MakeGenericType(typeof(T), valueType);
                    members.Add((Member)Activator.CreateInstance(member, property, type)!);
                }
                return members.ToArray();
            }
        }

        private static Member[] GetMembers<[DynamicallyAccessedMembers(DynamicallyAccessedMemberTypes.PublicProperties | DynamicallyAccessedMemberTypes.PublicParameterlessConstructor)] T>() where T : class
        {
            Member[] members = Members<T>.All;
            if (members.Length == 0)
            {
                throw new InvalidOperationException($"{typeof(T).Name} has no public property with a getter, a setter and a Variant type.");
            }
            return members;
        }

        private static DataTable ToTable<[DynamicallyAccessedMembers(DynamicallyAccessedMemberTypes.PublicProperties | DynamicallyAccessedMemberTypes.PublicParameterlessConstructor)] T>(IEnumerable<T> items) where T : class
        {
            Member[] members = GetMembers<T>();
            var table = new DataTable { RowName = typeof(T).Name };
            foreach (Member member in members)
            {
                table.AddColumn(member.Name, member.Type);
            }
            // Rows in chunks, so that only a few records exist at a time.
            const int chunkSize = 1024;
            var records = new Array<Dictionary>();
            foreach (T item in items)
            {
                var record = new Dictionary();
                foreach (Member member in members)
                {
                    Variant value = member.Get(item);
                    if (value.VariantType != Variant.Type.Nil)
                    {
                        record[member.Name] = value;
                    }
                }
                records.Add(record);
                if (records.Count == chunkSize)
                {
                    table.AddRows(records);
                    records = new Array<Dictionary>();
                }
            }
            table.AddRows(records);
            return table;
        }

        /// <summary>
        /// Creates a table from <paramref name="items"/>: one column per public property of <typeparamref name="T"/>,
        /// one row per item. A property that is <see langword="null"/> is an absent cell.
        /// <see cref="DataTable.RowName"/> is the name of the class.
        /// </summary>
        [RequiresDynamicCode("Creates generic types over the property types at run time.")]
        public static DataTable FromEnumerable<[DynamicallyAccessedMembers(DynamicallyAccessedMemberTypes.PublicProperties | DynamicallyAccessedMemberTypes.PublicParameterlessConstructor)] T>(this IEnumerable<T> items) where T : class
        {
            return ToTable(items);
        }

        /// <summary>
        /// Creates one <typeparamref name="T"/> per row of <paramref name="table"/> and sets its properties from the
        /// cells of the columns with the same name. A property without a cell (an absent cell, or no such column)
        /// keeps the value of the constructor; a column without a property is ignored. A column of another type than the
        /// property is converted by the engine (on a copy of the table); a cell that does not convert keeps the value of the constructor, with a warning.
        /// </summary>
        [RequiresDynamicCode("Creates generic types over the property types at run time.")]
        public static List<T> ToList<[DynamicallyAccessedMembers(DynamicallyAccessedMemberTypes.PublicProperties | DynamicallyAccessedMemberTypes.PublicParameterlessConstructor)] T>(this DataTable table) where T : class, new()
        {
            return ToList<T>(table, false);
        }

        // inPlace: the table is ours and may change its column types; else a copy is converted when needed.
        private static List<T> ToList<[DynamicallyAccessedMembers(DynamicallyAccessedMemberTypes.PublicProperties | DynamicallyAccessedMemberTypes.PublicParameterlessConstructor)] T>(DataTable table, bool inPlace) where T : class, new()
        {
            Member[] members = GetMembers<T>();
            DataTable source = table;
            var columns = new int[members.Length];
            for (int i = 0; i < members.Length; i++)
            {
                Member member = members[i];
                columns[i] = source.FindColumn(member.Name);
                if (columns[i] == -1 || member.Type == Variant.Type.Nil || source.GetColumnType(columns[i]) == member.Type)
                {
                    continue;
                }
                // A cell that does not convert is absent, so the property keeps the value of the constructor.
                if (!inPlace && ReferenceEquals(source, table))
                {
                    source = (DataTable)table.Duplicate();
                }
                DataTableValidation? validation = source.SetColumnType(columns[i], member.Type);
                if (validation is not null && !validation.IsValid())
                {
                    GD.PushWarning($"{typeof(T).Name}.{member.Name}: {validation.GetIssueCount()} cells do not convert to {member.Type} and keep the default.");
                }
            }
            int rows = source.GetRowCount();
            var list = new List<T>(rows);
            for (int row = 0; row < rows; row++)
            {
                var item = new T();
                for (int i = 0; i < members.Length; i++)
                {
                    if (columns[i] != -1 && source.HasCell(row, columns[i]))
                    {
                        members[i].Set(item, source.GetCell(row, columns[i]));
                    }
                }
                list.Add(item);
            }
            return list;
        }
        /// <summary>
        /// Reads the data file at <paramref name="path"/> (JSON, CSV, INI, XML, YAML, TOML or SQLite, by extension)
        /// into a list of <typeparamref name="T"/>. The cells are converted to the type of their property by the
        /// table; a cell that does not convert keeps the value of the constructor, and the engine prints a warning.
        /// Returns <see langword="null"/> if the file does not read.
        /// </summary>
        [RequiresDynamicCode("Creates generic types over the property types at run time.")]
        public static List<T>? LoadList<[DynamicallyAccessedMembers(DynamicallyAccessedMemberTypes.PublicProperties | DynamicallyAccessedMemberTypes.PublicParameterlessConstructor)] T>(string path, SerializerOptions? options = null) where T : class, new()
        {
            DataTable? table = DataTable.LoadTable(path, null, options);
            if (table is null)
            {
                return null;
            }
            return ToList<T>(table, true);
        }

        /// <summary>
        /// Writes <paramref name="items"/> to the data file at <paramref name="path"/>, in the format of its
        /// extension, as <see cref="FromEnumerable{T}"/> followed by <see cref="DataTable.Save"/>.
        /// </summary>
        [RequiresDynamicCode("Creates generic types over the property types at run time.")]
        public static Error SaveList<[DynamicallyAccessedMembers(DynamicallyAccessedMemberTypes.PublicProperties | DynamicallyAccessedMemberTypes.PublicParameterlessConstructor)] T>(this IEnumerable<T> items, string path, SerializerOptions? options = null) where T : class
        {
            return ToTable(items).Save(path, options);
        }
    }
}
