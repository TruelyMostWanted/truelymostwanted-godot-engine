using System;

#nullable enable

namespace Godot
{
    /// <summary>
    /// Marks the annotated method as a unit test.
    /// The method returns <see cref="bool"/>, <see cref="Error"/>, or a <see cref="System.Threading.Tasks.Task{TResult}"/>
    /// of one of them, has no parameters and may be private. Its class has to be a Godot script.
    /// </summary>
    [AttributeUsage(AttributeTargets.Method, AllowMultiple = false)]
    public sealed class TestAttribute : Attribute
    {
        /// <summary>
        /// The text in the list of tests. If empty, the name of the method is shown.
        /// </summary>
        public string Name { get; }

        /// <summary>
        /// Marks the annotated method as a unit test.
        /// </summary>
        /// <param name="name">The text in the list of tests. If empty or <see langword="null"/>, the name of the method is shown.</param>
        public TestAttribute(string? name = "")
        {
            Name = name ?? "";
        }
    }
}
