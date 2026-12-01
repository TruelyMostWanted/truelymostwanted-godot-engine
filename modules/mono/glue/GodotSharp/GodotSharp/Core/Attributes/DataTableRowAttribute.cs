using System;

#nullable enable

namespace Godot
{
    /// <summary>
    /// Makes the target <see langword="partial"/> class a row type of <see cref="DataTableRows{T}"/>: a source
    /// generator writes the typed column setters and getters (no reflection, safe for AOT and iOS). The columns are
    /// the public fields and properties with a public getter and setter of the type <see langword="long"/> and the
    /// other integer types, <see langword="float"/>, <see langword="double"/>, <see langword="bool"/>,
    /// <see langword="string"/>, <see cref="StringName"/> and enums. Other members are skipped;
    /// <see cref="IgnoreMemberAttribute"/> skips a member too. The class needs a public parameterless constructor;
    /// it can be a plain class, a <see cref="RefCounted"/> or a <see cref="Resource"/>.
    /// </summary>
    [AttributeUsage(AttributeTargets.Class)]
    public sealed class DataTableRowAttribute : Attribute
    {
        /// <summary>
        /// The column that identifies a row, for <see cref="DataTableRows{T}.GetByKey"/>: a member name or the
        /// name set by <see cref="DataTableRowColumnAttribute"/>. Empty: no key.
        /// </summary>
        public string KeyColumn { get; set; } = "";
    }

    /// <summary>
    /// The name of the file column of the target member of a <see cref="DataTableRowAttribute"/> class, if it is
    /// not the name of the member. Columns are matched ignoring case.
    /// </summary>
    [AttributeUsage(AttributeTargets.Field | AttributeTargets.Property)]
    public sealed class DataTableRowColumnAttribute : Attribute
    {
        /// <summary>The name of the column in the file.</summary>
        public string Name { get; }

        /// <summary>Sets the column name of the member.</summary>
        public DataTableRowColumnAttribute(string name)
        {
            Name = name;
        }
    }
}
