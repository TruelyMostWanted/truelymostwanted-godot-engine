using System.Collections.Immutable;
using System.IO;
using System.Linq;
using System.Threading;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Diagnostics;

namespace Godot.SourceGenerators
{
    [DiagnosticAnalyzer(LanguageNames.CSharp)]
    public sealed class TestMethodAnalyzer : DiagnosticAnalyzer
    {
        private const string TestAttr = "Godot.TestAttribute";
        private const string ErrorEnum = "Godot.Error";
        private const string GenericTask = "System.Threading.Tasks.Task<TResult>";

        public override ImmutableArray<DiagnosticDescriptor> SupportedDiagnostics
            => ImmutableArray.Create(
                Common.TestMethodReturnTypeRule,
                Common.TestMethodMustNotHaveParametersRule,
                Common.TestMethodMustBeInGodotScriptRule);

        public override void Initialize(AnalysisContext context)
        {
            context.ConfigureGeneratedCodeAnalysis(GeneratedCodeAnalysisFlags.None);
            context.EnableConcurrentExecution();
            context.RegisterSymbolAction(AnalyzeMethod, SymbolKind.Method);
        }

        private static void AnalyzeMethod(SymbolAnalysisContext context)
        {
            var method = (IMethodSymbol)context.Symbol;

            if (!method.GetAttributes().Any(a => a.AttributeClass?.FullQualifiedNameOmitGlobal() == TestAttr))
                return;

            if (!IsTestReturnType(method.ReturnType))
                Report(Common.TestMethodReturnTypeRule);

            if (method.Parameters.Length > 0 || method.IsGenericMethod)
                Report(Common.TestMethodMustNotHaveParametersRule);

            if (!IsGodotScript(method.ContainingType, context.CancellationToken))
                Report(Common.TestMethodMustBeInGodotScriptRule);

            void Report(DiagnosticDescriptor rule)
            {
                context.ReportDiagnostic(Diagnostic.Create(
                    rule,
                    method.Locations.FirstLocationWithSourceTreeOrDefault()));
            }
        }

        private static bool IsTestReturnType(ITypeSymbol type)
        {
            if (type is INamedTypeSymbol { IsGenericType: true } namedType &&
                namedType.ConstructedFrom.FullQualifiedNameOmitGlobal() == GenericTask)
            {
                type = namedType.TypeArguments[0];
            }

            return type.SpecialType == SpecialType.System_Boolean || type.FullQualifiedNameOmitGlobal() == ErrorEnum;
        }

        // The same conditions as in ScriptPathAttributeGenerator: only these classes are known as scripts.
        private static bool IsGodotScript(INamedTypeSymbol type, CancellationToken cancellationToken)
        {
            return type.ContainingType == null &&
                   type.BaseType.InheritsFrom("GodotSharp", GodotClasses.GodotObject) &&
                   type.DeclaringSyntaxReferences.Any(reference =>
                       Path.GetFileNameWithoutExtension(reference.SyntaxTree.FilePath) == type.Name &&
                       reference.GetSyntax(cancellationToken) is ClassDeclarationSyntax cds && cds.IsPartial());
        }
    }
}
