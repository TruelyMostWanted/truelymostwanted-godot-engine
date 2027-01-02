using System;

namespace GodotTools.Export.Web
{
    /// <summary>Something the user can repair. Its text is a whole sentence for the export messages.</summary>
    internal sealed class WebExportException : Exception
    {
        public WebExportException(string message) : base(message)
        {
        }
    }
}
