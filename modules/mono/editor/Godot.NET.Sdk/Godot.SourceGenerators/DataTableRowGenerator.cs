using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Text;

namespace Godot.SourceGenerators
{
    /// <summary>
    /// Implements <c>Godot.IDataTableRow&lt;T&gt;</c> for a partial class with <c>[DataTableRow]</c>: one switch per
    /// kind (int, float, bool, text), no reflection and no delegates, so it works with AOT and iOS.
    /// </summary>
    [Generator]
    public class DataTableRowGenerator : ISourceGenerator
    {
        private const string RowAttribute = "Godot.DataTableRowAttribute";
        private const string ColumnAttribute = "Godot.DataTableRowColumnAttribute";
        private const string IgnoreAttribute = "Godot.IgnoreMemberAttribute";

        // Inside the partial containing types only the name and the type parameters are written.
        private static readonly SymbolDisplayFormat NameFormat = new SymbolDisplayFormat(
            typeQualificationStyle: SymbolDisplayTypeQualificationStyle.NameOnly,
            genericsOptions: SymbolDisplayGenericsOptions.IncludeTypeParameters);

        private enum Kind
        {
            Int,
            Float,
            Bool,
            Text,
            Enum,
        }

        private sealed class Column
        {
            public string Member = "";
            public string Name = "";
            public Kind Kind;
            public ITypeSymbol Type = null!;
        }

        public void Initialize(GeneratorInitializationContext context)
        {
        }

        public void Execute(GeneratorExecutionContext context)
        {
            if (context.IsGodotSourceGeneratorDisabled("DataTableRow"))
                return;

            // A partial class has one declaration per part; I key by the full name (a HashSet of symbols trips RS1024).
            var seen = new HashSet<string>(StringComparer.Ordinal);

            foreach (var tree in context.Compilation.SyntaxTrees)
            {
                SemanticModel? model = null;
                foreach (var cds in tree.GetRoot().DescendantNodes().OfType<TypeDeclarationSyntax>())
                {
                    if (cds.AttributeLists.Count == 0)
                        continue;

                    model ??= context.Compilation.GetSemanticModel(tree);
                    if (model.GetDeclaredSymbol(cds) is not INamedTypeSymbol symbol || !HasAttribute(symbol, RowAttribute))
                        continue;

                    if (!seen.Add(symbol.ToDisplayString(SymbolDisplayFormat.FullyQualifiedFormat)))
                        continue;

                    if (cds is not ClassDeclarationSyntax || !cds.IsPartial() || symbol.IsGenericType ||
                        (cds.IsNested() && !cds.AreAllOuterTypesPartial(out _)))
                    {
                        context.ReportDiagnostic(Diagnostic.Create(
                            Common.DataTableRowMustBePartialRule,
                            symbol.Locations.FirstLocationWithSourceTreeOrDefault(),
                            symbol.ToDisplayString()));
                        continue;
                    }

                    Visit(context, symbol);
                }
            }
        }

        private static bool HasAttribute(ISymbol symbol, string fullName) =>
            symbol.GetAttributes().Any(a => a.AttributeClass?.ToDisplayString() == fullName);

        private static AttributeData? GetAttribute(ISymbol symbol, string fullName) =>
            symbol.GetAttributes().FirstOrDefault(a => a.AttributeClass?.ToDisplayString() == fullName);

        private static bool TryGetKind(ITypeSymbol type, out Kind kind)
        {
            kind = Kind.Text;
            if (type.TypeKind == TypeKind.Enum)
            {
                kind = Kind.Enum;
                return true;
            }

            switch (type.SpecialType)
            {
                case SpecialType.System_Byte:
                case SpecialType.System_SByte:
                case SpecialType.System_Int16:
                case SpecialType.System_UInt16:
                case SpecialType.System_Int32:
                case SpecialType.System_UInt32:
                case SpecialType.System_Int64:
                case SpecialType.System_UInt64:
                    kind = Kind.Int;
                    return true;
                case SpecialType.System_Single:
                case SpecialType.System_Double:
                    kind = Kind.Float;
                    return true;
                case SpecialType.System_Boolean:
                    kind = Kind.Bool;
                    return true;
                case SpecialType.System_String:
                    kind = Kind.Text;
                    return true;
            }

            if (type.ToDisplayString() == "Godot.StringName")
            {
                kind = Kind.Text;
                return true;
            }

            return false;
        }

        // Members of the base classes first, then the class itself, each in declaration order.
        private static List<Column> CollectColumns(GeneratorExecutionContext context, INamedTypeSymbol symbol)
        {
            var chain = new List<INamedTypeSymbol>();
            for (var type = symbol; type != null && type.SpecialType != SpecialType.System_Object; type = type.BaseType)
                chain.Add(type);
            chain.Reverse();

            var columns = new List<Column>();
            var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (var type in chain)
            {
                foreach (var member in type.GetMembers())
                {
                    if (member.IsStatic || member.DeclaredAccessibility != Accessibility.Public ||
                        member.IsImplicitlyDeclared || HasAttribute(member, IgnoreAttribute))
                        continue;

                    ITypeSymbol memberType;
                    switch (member)
                    {
                        case IFieldSymbol { IsConst: false, IsReadOnly: false } field:
                            memberType = field.Type;
                            break;
                        case IPropertySymbol { IsIndexer: false, GetMethod: { DeclaredAccessibility: Accessibility.Public }, SetMethod: { DeclaredAccessibility: Accessibility.Public, IsInitOnly: false } } property:
                            memberType = property.Type;
                            break;
                        default:
                            continue;
                    }

                    if (!TryGetKind(memberType, out var kind))
                    {
                        // Only members of this class are reported, not those of the base classes.
                        if (SymbolEqualityComparer.Default.Equals(type, symbol))
                        {
                            context.ReportDiagnostic(Diagnostic.Create(
                                Common.DataTableRowMemberTypeNotSupportedRule,
                                member.Locations.FirstLocationWithSourceTreeOrDefault(),
                                member.Name, memberType.ToDisplayString()));
                        }
                        continue;
                    }

                    // A member that hides a member of a base class with the same name replaces its column.
                    int hidden = columns.FindIndex(c => c.Member == member.Name);
                    if (hidden >= 0)
                    {
                        names.Remove(columns[hidden].Name);
                        columns.RemoveAt(hidden);
                    }

                    var attribute = GetAttribute(member, ColumnAttribute);
                    string name = attribute?.ConstructorArguments.FirstOrDefault().Value as string ?? member.Name;
                    if (name.Length == 0 || !names.Add(name))
                    {
                        context.ReportDiagnostic(Diagnostic.Create(
                            Common.DataTableRowDuplicateColumnRule,
                            member.Locations.FirstLocationWithSourceTreeOrDefault(),
                            member.Name, name));
                        continue;
                    }

                    columns.Add(new Column { Member = member.Name, Name = name, Kind = kind, Type = memberType });
                }
            }

            return columns;
        }

        private static string Quote(string text) => "\"" + text.Replace("\\", "\\\\").Replace("\"", "\\\"") + "\"";

        private static void Visit(GeneratorExecutionContext context, INamedTypeSymbol symbol)
        {
            var columns = CollectColumns(context, symbol);

            string key = "";
            var rowAttribute = GetAttribute(symbol, RowAttribute);
            if (rowAttribute != null)
            {
                foreach (var pair in rowAttribute.NamedArguments)
                {
                    if (pair.Key == "KeyColumn" && pair.Value.Value is string value)
                        key = columns.FirstOrDefault(c => c.Member == value)?.Name ?? value;
                }
            }

            INamespaceSymbol namespaceSymbol = symbol.ContainingNamespace;
            string classNs = namespaceSymbol != null && !namespaceSymbol.IsGlobalNamespace
                ? namespaceSymbol.FullQualifiedNameOmitGlobal()
                : string.Empty;
            bool hasNamespace = classNs.Length != 0;

            string uniqueHint = symbol.FullQualifiedNameOmitGlobal().SanitizeQualifiedNameForUniqueHint()
                                + "_DataTableRow.generated";

            var source = new StringBuilder();
            source.Append("#nullable enable\n\n");

            if (hasNamespace)
            {
                source.Append("namespace ");
                source.Append(classNs);
                source.Append(" {\n\n");
            }

            int outerCount = 0;
            void AppendContainingTypes(INamedTypeSymbol? containingType)
            {
                if (containingType == null)
                    return;
                AppendContainingTypes(containingType.ContainingType);
                source.Append("partial ");
                source.Append(containingType.GetDeclarationKeyword());
                source.Append(" ");
                source.Append(containingType.ToDisplayString(NameFormat));
                source.Append("\n{\n");
                outerCount++;
            }

            AppendContainingTypes(symbol.ContainingType);

            string self = symbol.ToDisplayString(NameFormat);
            string iface = "global::Godot.IDataTableRow<" + self + ">";

            source.Append("partial class ").Append(self).Append(" : ").Append(iface).Append("\n{\n");

            source.Append("    private static readonly global::Godot.DataTableRowSlot[] __DataTableRowColumns = new global::Godot.DataTableRowSlot[]\n    {\n");
            foreach (var column in columns)
            {
                string kind = column.Kind switch
                {
                    Kind.Int => "Int",
                    Kind.Float => "Float",
                    Kind.Bool => "Bool",
                    _ => "Text",
                };
                source.Append("        new global::Godot.DataTableRowSlot(").Append(Quote(column.Name))
                    .Append(", global::Godot.DataTableRowKind.").Append(kind).Append("),\n");
            }
            source.Append("    };\n\n");

            source.Append("    static global::Godot.DataTableRowSlot[] ").Append(iface).Append(".RowColumns => __DataTableRowColumns;\n");
            source.Append("    static string ").Append(iface).Append(".RowKeyColumn => ").Append(Quote(key)).Append(";\n\n");

            AppendSetter(source, iface, "SetRowInt", "long", columns, Kind.Int, (c, v) =>
                $"{c.Member} = unchecked(({c.Type.ToDisplayString(SymbolDisplayFormat.FullyQualifiedFormat)}){v});");
            AppendSetter(source, iface, "SetRowFloat", "double", columns, Kind.Float, (c, v) =>
                $"{c.Member} = ({c.Type.ToDisplayString(SymbolDisplayFormat.FullyQualifiedFormat)}){v};");
            AppendSetter(source, iface, "SetRowBool", "bool", columns, Kind.Bool, (c, v) => $"{c.Member} = {v};");
            AppendTextSetter(source, iface, columns);

            AppendGetter(source, iface, "GetRowInt", "long", "0", columns, Kind.Int, c => $"return unchecked((long){c.Member});");
            AppendGetter(source, iface, "GetRowFloat", "double", "0.0", columns, Kind.Float, c => $"return {c.Member};");
            AppendGetter(source, iface, "GetRowBool", "bool", "false", columns, Kind.Bool, c => $"return {c.Member};");
            AppendTextGetter(source, iface, columns);

            source.Append("}\n");

            for (int i = 0; i < outerCount; i++)
                source.Append("}\n");

            if (hasNamespace)
                source.Append("\n}\n");

            context.AddSource(uniqueHint, SourceText.From(source.ToString(), Encoding.UTF8));
        }

        private static void AppendSetter(StringBuilder source, string iface, string method, string valueType,
            List<Column> columns, Kind kind, Func<Column, string, string> assign)
        {
            source.Append("    void ").Append(iface).Append('.').Append(method).Append("(int slot, ").Append(valueType).Append(" value)\n    {\n        switch (slot)\n        {\n");
            for (int slot = 0; slot < columns.Count; slot++)
            {
                if (columns[slot].Kind != kind)
                    continue;
                source.Append("            case ").Append(slot).Append(":\n                ")
                    .Append(assign(columns[slot], "value")).Append("\n                break;\n");
            }
            source.Append("            default:\n                break;\n        }\n    }\n\n");
        }

        private static void AppendGetter(StringBuilder source, string iface, string method, string valueType, string fallback,
            List<Column> columns, Kind kind, Func<Column, string> read)
        {
            source.Append("    ").Append(valueType).Append(' ').Append(iface).Append('.').Append(method).Append("(int slot)\n    {\n        switch (slot)\n        {\n");
            for (int slot = 0; slot < columns.Count; slot++)
            {
                if (columns[slot].Kind != kind)
                    continue;
                source.Append("            case ").Append(slot).Append(":\n                ").Append(read(columns[slot])).Append('\n');
            }
            source.Append("            default:\n                break;\n        }\n        return ").Append(fallback).Append(";\n    }\n\n");
        }

        private static IEnumerable<IFieldSymbol> EnumMembers(ITypeSymbol type) =>
            type.GetMembers().OfType<IFieldSymbol>().Where(f => f.HasConstantValue);

        private static void AppendTextSetter(StringBuilder source, string iface, List<Column> columns)
        {
            source.Append("    void ").Append(iface).Append(".SetRowText(int slot, string value)\n    {\n        switch (slot)\n        {\n");
            for (int slot = 0; slot < columns.Count; slot++)
            {
                var column = columns[slot];
                if (column.Kind == Kind.Text)
                {
                    source.Append("            case ").Append(slot).Append(":\n                ").Append(column.Member)
                        .Append(" = value;\n                break;\n");
                }
                else if (column.Kind == Kind.Enum)
                {
                    string type = column.Type.ToDisplayString(SymbolDisplayFormat.FullyQualifiedFormat);
                    source.Append("            case ").Append(slot).Append(":\n");
                    source.Append("                if (long.TryParse(value, global::System.Globalization.NumberStyles.Integer, global::System.Globalization.CultureInfo.InvariantCulture, out long n" + slot + "))\n");
                    source.Append("                    ").Append(column.Member).Append(" = unchecked((").Append(type).Append(")n").Append(slot).Append(");\n");
                    foreach (var member in EnumMembers(column.Type))
                    {
                        source.Append("                else if (string.Equals(value, ").Append(Quote(member.Name))
                            .Append(", global::System.StringComparison.OrdinalIgnoreCase))\n                    ")
                            .Append(column.Member).Append(" = ").Append(type).Append('.').Append(member.Name).Append(";\n");
                    }
                    source.Append("                break;\n");
                }
            }
            source.Append("            default:\n                break;\n        }\n    }\n\n");
        }

        private static void AppendTextGetter(StringBuilder source, string iface, List<Column> columns)
        {
            source.Append("    string ").Append(iface).Append(".GetRowText(int slot)\n    {\n        switch (slot)\n        {\n");
            for (int slot = 0; slot < columns.Count; slot++)
            {
                var column = columns[slot];
                if (column.Kind == Kind.Text)
                {
                    source.Append("            case ").Append(slot).Append(":\n                return ").Append(column.Member)
                        .Append(column.Type.IsReferenceType ? "?.ToString() ?? \"\";\n" : ".ToString();\n");
                }
                else if (column.Kind == Kind.Enum)
                {
                    string type = column.Type.ToDisplayString(SymbolDisplayFormat.FullyQualifiedFormat);
                    source.Append("            case ").Append(slot).Append(":\n");
                    foreach (var member in EnumMembers(column.Type))
                    {
                        source.Append("                if (").Append(column.Member).Append(" == ").Append(type).Append('.').Append(member.Name)
                            .Append(")\n                    return ").Append(Quote(member.Name)).Append(";\n");
                    }
                    source.Append("                return unchecked((long)").Append(column.Member)
                        .Append(").ToString(global::System.Globalization.CultureInfo.InvariantCulture);\n");
                }
            }
            source.Append("            default:\n                break;\n        }\n        return \"\";\n    }\n");
        }
    }
}
