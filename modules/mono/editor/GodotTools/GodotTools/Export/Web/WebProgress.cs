using System;
using Godot;
using GodotTools.Internals;
using Stopwatch = System.Diagnostics.Stopwatch;

namespace GodotTools.Export.Web
{
    /// <summary>
    /// The progress window of the web export, with a button to cancel. Without a window each step is one line.
    /// </summary>
    internal sealed class WebProgress : IDisposable
    {
        private readonly EditorProgress _progress;
        private readonly Stopwatch _time = new();
        private readonly Stopwatch _sinceUpdate = Stopwatch.StartNew();
        private string _step = string.Empty;
        private readonly int _stepCount;
        private int _position;

        public static bool HasWindow { get; } = DisplayServer.GetName() != "headless";

        /// <param name="title">What is going on.</param>
        /// <param name="stepCount">How many steps there are.</param>
        /// <param name="amount">The end of the bar.</param>
        public WebProgress(string title, int stepCount, int amount)
        {
            _stepCount = stepCount;
            _progress = new EditorProgress("csharp_web", title, amount, canCancel: true);
        }

        /// <summary>Names the step that starts now.</summary>
        /// <param name="step">What it does.</param>
        /// <param name="number">The first one is 1.</param>
        /// <param name="position">Where the bar stands. By default the steps are equally long.</param>
        public void Start(string step, int number, int position = -1)
        {
            _step = "Step {0} of {1}: {2}".TTR().Replace("{0}", number.ToString())
                .Replace("{1}", _stepCount.ToString()).Replace("{2}", step);
            _position = position >= 0 ? position : number - 1;
            _time.Restart();
            Show(_step + "...");
        }

        /// <summary>Keeps the window alive while a step runs. Has to be called often.</summary>
        /// <param name="detail">How far the step is. By default its time.</param>
        /// <param name="position">Where the bar stands now.</param>
        /// <exception cref="OperationCanceledException">The user canceled.</exception>
        public void Update(string? detail = null, int position = -1)
        {
            if (position >= 0)
                _position = position;
            // Every call draws the whole editor, so most of them only look at the clock.
            if (!HasWindow || _sinceUpdate.ElapsedMilliseconds < 50)
                return;
            Show($"{_step}... {detail ?? _time.Elapsed.ToString(@"m\:ss")}");
        }

        private void Show(string text)
        {
            if (_progress.TryStep(text, _position))
                throw new OperationCanceledException();
            _sinceUpdate.Restart();
        }

        public void Dispose() => _progress.Dispose();
    }
}
