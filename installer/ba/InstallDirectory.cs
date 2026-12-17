using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace Muffin.Setup
{
    internal static class InstallDirectory
    {
        // Same component as MuffinExe in the MSI and WindowsUpdater::installedCopy.
        private const string ExecutableComponent = "{d2e3f4a5-b6c7-4d8e-9f0a-1b2c3d4e5f6a}";

        [DllImport("msi.dll", CharSet = CharSet.Unicode)]
        private static extern int MsiLocateComponent(string component, StringBuilder path, ref uint length);

        internal static string Installed()
        {
            var path = new StringBuilder(32768);
            var length = (uint)path.Capacity;
            return MsiLocateComponent(ExecutableComponent, path, ref length) == 3 // INSTALLSTATE_LOCAL
                ? Path.GetDirectoryName(path.ToString())
                : null;
        }

        internal static string Default => Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), "Muffin");

        // The BA runs before elevation. Check the destination without creating
        // files; Windows Installer performs the actual writes after consent.
        internal static bool TryNormalize(string input, out string directory)
        {
            directory = null;
            var path = input?.Trim().Replace('/', '\\').TrimEnd('\\');
            if (string.IsNullOrEmpty(path) || !Regex.IsMatch(path, @"^[A-Za-z]:\\.+")) return false;

            try
            {
                var invalid = Path.GetInvalidFileNameChars();
                foreach (var part in path.Substring(3).Split('\\'))
                {
                    if (part.Length == 0 || part.EndsWith(".") || part.EndsWith(" ") ||
                        part.IndexOfAny(invalid) >= 0 ||
                        Regex.IsMatch(part, @"^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(\.|$)", RegexOptions.IgnoreCase))
                        return false;
                }
                var drive = new DriveInfo(path.Substring(0, 3));
                if (!drive.IsReady || drive.DriveType != DriveType.Fixed) return false;
                var full = Path.GetFullPath(path);
                for (var current = full; current != null; current = Path.GetDirectoryName(current))
                {
                    if (File.Exists(current)) return false;
                }
                directory = full;
                return true;
            }
            catch (Exception error) when (error is IOException || error is ArgumentException ||
                                          error is UnauthorizedAccessException || error is NotSupportedException ||
                                          error is System.Security.SecurityException)
            {
                return false;
            }
        }
    }
}
