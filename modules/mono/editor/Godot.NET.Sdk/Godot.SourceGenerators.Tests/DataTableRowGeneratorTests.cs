using System.Threading.Tasks;
using Xunit;

namespace Godot.SourceGenerators.Tests;

public class DataTableRowGeneratorTests
{
    [Fact]
    public async Task Item()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowItem.cs",
            "DataTableRowItem_DataTableRow.generated.cs"
        );
    }

    [Fact]
    public async Task NotPartial()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowNotPartial.GD0501.cs"
        );
    }

    [Fact]
    public async Task Nested()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowNested.cs",
            "RowTests.RowOuter.Inner_DataTableRow.generated.cs",
            "RowTests.RowOuter.Mid.Deep_DataTableRow.generated.cs"
        );
    }

    [Fact]
    public async Task GenericNotAllowed()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowGeneric.GD0501.cs"
        );
    }

    [Fact]
    public async Task RecordNotAllowed()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowRecord.GD0501.cs"
        );
    }

    [Fact]
    public async Task NestedNotPartial()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowNestedNotPartial.GD0501.cs"
        );
    }

    [Fact]
    public async Task UnsupportedMemberTypes()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowUnsupported.cs",
            "DataTableRowUnsupported_DataTableRow.generated.cs"
        );
    }

    [Fact]
    public async Task Inheritance()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowInheritance.cs",
            "DataTableRowInheritance_DataTableRow.generated.cs"
        );
    }

    [Fact]
    public async Task Enums()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowEnums.cs",
            "DataTableRowEnums_DataTableRow.generated.cs"
        );
    }

    [Fact]
    public async Task KeyOnRenamedMemberAndDuplicateColumn()
    {
        await CSharpSourceGeneratorVerifier<DataTableRowGenerator>.Verify(
            "DataTableRowKeyAndText.cs",
            "DataTableRowKeyAndText_DataTableRow.generated.cs"
        );
    }
}
