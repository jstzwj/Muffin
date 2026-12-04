using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using Microsoft.Win32.SafeHandles;
using WixToolset.Mba.Core;

namespace Muffin.Setup
{
    // The downloaded, verified bundle is also the updater helper. It owns no
    // installed Qt DLLs and does not start MSI until the old process is gone.
    internal sealed class UpdateHandoff : IDisposable
    {
        private const uint ProcessQueryLimitedInformation = 0x1000;
        private const uint Synchronize = 0x00100000;
        private const uint WaitSignaled = 0;
        private const uint WaitTimeout = 258;
        private const int ErrorInvalidParameter = 87;
        private const uint EditorExitGraceMs = 250;

        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern SafeProcessHandle OpenProcess(uint access, bool inheritHandle, int processId);

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        private static extern bool QueryFullProcessImageName(SafeProcessHandle process, uint flags,
                                                            StringBuilder fileName, ref int length);

        [DllImport("kernel32.dll", SetLastError = true)]
        private static extern uint WaitForSingleObject(SafeProcessHandle process, uint milliseconds);

        private readonly SafeProcessHandle _parent;
        private readonly string _application;
        private readonly string _ready;
        private readonly object _decisionLock = new object();
        private bool _parentExited;

        private UpdateHandoff(SafeProcessHandle parent, string application, string ready)
        {
            _parent = parent;
            _application = application;
            _ready = ready;
        }

        internal static UpdateHandoff FromCommand(IBootstrapperCommand command)
        {
            // Burn filters its own switches, but custom BAs must explicitly
            // consume variable assignments. Hidden/Overridable authoring does
            // not copy command-line values into Engine.GetVariableString().
            // Whitelist this one protocol argument rather than accepting
            // arbitrary overrides of installer variables.
            string token = null;
            var parsed = command.ParseCommandLine();
            foreach (var variable in parsed.Variables)
            {
                if (!string.Equals(variable.Key, "MuffinUpdate", StringComparison.OrdinalIgnoreCase)) continue;
                if (token != null || string.IsNullOrEmpty(variable.Value))
                    throw new ArgumentException("Missing or duplicate update handoff.");
                token = variable.Value;
            }
            foreach (var argument in parsed.UnknownCommandLineArgs)
            {
                var name = argument.TrimStart('-', '/');
                var separator = name.IndexOf('=');
                if (separator >= 0) name = name.Substring(0, separator);
                if (string.Equals(name, "MuffinUpdate", StringComparison.OrdinalIgnoreCase))
                    throw new ArgumentException("Invalid update handoff assignment.");
            }
            if (token == null) return null; // Ordinary interactive/quiet installation.
            if (command.Action != LaunchAction.Install || command.Display != Display.Passive)
                throw new ArgumentException("In-app updates require passive install mode.");
            return Parse(token);
        }

        private static bool IsReadyName(string name)
        {
            // Keep compatibility with editors released before per-attempt IDs.
            if (name == "update.ready") return true;
            return name.StartsWith("update-", StringComparison.Ordinal) &&
                   name.EndsWith(".ready", StringComparison.Ordinal) && name.Length == 45 &&
                   Guid.TryParseExact(name.Substring(7, 32), "N", out _);
        }

        private static string ImagePath(SafeProcessHandle process)
        {
            var path = new StringBuilder(32768);
            var length = path.Capacity;
            if (!QueryFullProcessImageName(process, 0, path, ref length))
                throw new Win32Exception(Marshal.GetLastWin32Error());
            return Path.GetFullPath(path.ToString());
        }

        private static bool HasExited(SafeProcessHandle process, uint milliseconds = 0)
        {
            switch (WaitForSingleObject(process, milliseconds))
            {
                case WaitSignaled: return true;
                case WaitTimeout: return false;
                default: throw new Win32Exception(Marshal.GetLastWin32Error());
            }
        }

        internal static UpdateHandoff Parse(string token)
        {
            var parts = token.Split(':');
            if (parts.Length != 3 || !int.TryParse(parts[0], out var pid) || pid <= 0)
                throw new ArgumentException("Invalid update handoff.");
            var application = Path.GetFullPath(Encoding.UTF8.GetString(Convert.FromBase64String(parts[1])));
            var ready = Path.GetFullPath(Encoding.UTF8.GetString(Convert.FromBase64String(parts[2])));
            if (!string.Equals(Path.GetFileName(application), "Muffin.exe", StringComparison.OrdinalIgnoreCase) ||
                !IsReadyName(Path.GetFileName(ready)) || !Directory.Exists(Path.GetDirectoryName(ready)))
                throw new ArgumentException("Invalid update handoff paths.");
            var parent = OpenProcess(ProcessQueryLimitedInformation | Synchronize, false, pid);
            try
            {
                if (parent.IsInvalid)
                    throw new Win32Exception(Marshal.GetLastWin32Error());
                // Keep the same process object from identity validation until exit.
                if (!string.Equals(ImagePath(parent), application, StringComparison.OrdinalIgnoreCase))
                    throw new ArgumentException("Update parent does not match the installed application.");
                return new UpdateHandoff(parent, application, ready);
            }
            catch { parent.Dispose(); throw; }
        }

        internal void Cancel()
        {
            // CreateNew arbitrates with the editor's install decision. If
            // cancellation wins, the editor cannot commit a restart even if
            // it checked the cancel marker just before we wrote it.
            lock (_decisionLock)
            {
                try
                {
                    using (var decision = new FileStream(_ready + ".decision", FileMode.CreateNew, FileAccess.Write, FileShare.Read))
                    {
                        var bytes = Encoding.ASCII.GetBytes("cancel");
                        decision.Write(bytes, 0, bytes.Length);
                    }
                }
                catch (IOException) when (File.Exists(_ready + ".decision")) { }
                File.WriteAllText(_ready + ".cancel", "cancel");
            }
        }

        private string Decision()
        {
            try { return File.ReadAllText(_ready + ".decision"); }
            catch (IOException) { return null; }
        }

        internal bool WaitForExit(Func<bool> canceled = null)
        {
            if (File.Exists(_ready + ".cancel") || (canceled?.Invoke() ?? false))
            {
                Cancel();
                if (Decision() == "cancel")
                    return false;
            }
            File.WriteAllText(_ready, "ready");
            var elapsed = Stopwatch.StartNew();
            while (!HasExited(_parent, 100))
            {
                if (elapsed.Elapsed.TotalSeconds > 120)
                    return false;
                if (File.Exists(_ready + ".cancel") || (canceled?.Invoke() ?? false))
                {
                    Cancel();
                    // If the editor won the decision, it is already exiting.
                    // Wait for it so Relaunch restores the canceled session.
                    if (Decision() == "cancel")
                        return false;
                }
            }
            _parentExited = true;
            // A process exit is not approval: the editor may have crashed or
            // the handoff may have timed out immediately before it exited.
            if (Decision() != "install" || File.Exists(_ready + ".cancel") || (canceled?.Invoke() ?? false))
                return false;
            // Refuse to update a copy that is still in use by another process.
            // Neither the editor nor the installer force-terminates writers.
            return !HasRunningEditorAtApplicationPath();
        }

        private bool HasRunningEditorAtApplicationPath()
        {
            var editors = Process.GetProcessesByName("Muffin");
            try
            {
                foreach (var editor in editors)
                {
                    using (var process = OpenProcess(ProcessQueryLimitedInformation | Synchronize, false, editor.Id))
                    {
                        if (process.IsInvalid)
                        {
                            // A process can exit between the name snapshot and OpenProcess.
                            // Any other error leaves a potentially running editor unverified.
                            if (Marshal.GetLastWin32Error() == ErrorInvalidParameter)
                                continue;
                            return true;
                        }
                        if (HasExited(process))
                            continue;
                        try
                        {
                            if (string.Equals(ImagePath(process), _application, StringComparison.OrdinalIgnoreCase) &&
                                !HasExited(process))
                                return true;
                        }
                        catch (Win32Exception)
                        {
                            // Windows can deny the image query during teardown before
                            // the process handle is signaled. Wait on that exact process
                            // and keep the update blocked if it is still running.
                            if (!HasExited(process, EditorExitGraceMs))
                                return true;
                        }
                    }
                }
                return false;
            }
            finally { foreach (var editor in editors) editor.Dispose(); }
        }

        internal void Relaunch(int status)
        {
            if (!_parentExited || !File.Exists(_application))
                return;
            // BA runs unelevated; Burn elevates its engine, not this launch.
            Process.Start(new ProcessStartInfo(_application)
            {
                UseShellExecute = false,
                WorkingDirectory = Path.GetDirectoryName(_application),
                Arguments = "--update-result " + unchecked((uint)status).ToString(System.Globalization.CultureInfo.InvariantCulture),
            });
        }

        internal void MarkFinished()
        {
            File.WriteAllText(Path.Combine(Path.GetDirectoryName(_ready), "update.finished"), "finished");
        }

        public void Dispose() { _parent.Dispose(); }
    }
}
