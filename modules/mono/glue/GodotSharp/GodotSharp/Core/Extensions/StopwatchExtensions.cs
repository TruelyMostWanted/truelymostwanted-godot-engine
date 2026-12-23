namespace Godot
{
    public partial class Stopwatch
    {
        /// <summary>
        /// Converts this <see cref="Stopwatch"/> to the text of its measured time, such as
        /// <c>00:00:00.002400</c>. <see cref="GD.Print(object[])"/> shows the same text.
        /// </summary>
        /// <returns>The text of <see cref="Elapsed"/>.</returns>
        public override string ToString()
        {
            // GodotObject.ToString() does not call _to_string() of the engine class.
            return Elapsed.ToString();
        }
    }
}
