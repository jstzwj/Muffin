using System;
using System.ComponentModel;
using System.Windows;
using System.Windows.Interop;
using Muffin.Setup.Ui;

namespace Muffin.Setup
{
    public partial class MainWindow : Window, System.Windows.Forms.IWin32Window
    {
        private readonly SetupModel _model;
        private bool _closeIssued;
        private bool _finished;

        public MainWindow(SetupModel model)
        {
            _model = model;
            // UI-thread exceptions crash the process, which MuffinBa's
            // AppDomain.UnhandledException hook reports to the engine log.
            InitializeComponent();

            var dark = Win32Interop.SystemPrefersDarkTheme();
            var palette = new ResourceDictionary
            {
                Source = new Uri($"pack://application:,,,/MuffinBootstrapperUI;component/Ui/Palette.{(dark ? "Dark" : "Light")}.xaml"),
            };
            Resources.MergedDictionaries.Add(palette);

            DataContext = _model;

            SourceInitialized += (s, e) =>
                Win32Interop.ApplyModernChrome(new WindowInteropHelper(this).Handle, dark);
        }

        /// <summary>Native HWND handed to Engine.Apply for UAC/Splash suppression.</summary>
        public IntPtr Handle => new WindowInteropHelper(this).Handle;

        private void OnBrowseFolder(object sender, RoutedEventArgs e)
        {
            if (!_model.CanChooseFolder) return;
            using (var picker = new System.Windows.Forms.FolderBrowserDialog())
            {
                picker.Description = _model.InstallFolderLabel;
                if (System.IO.Directory.Exists(_model.InstallFolder))
                    picker.SelectedPath = _model.InstallFolder;
                if (picker.ShowDialog(this) == System.Windows.Forms.DialogResult.OK)
                    _model.InstallFolder = picker.SelectedPath;
            }
        }

        private void OnCloseClick(object sender, RoutedEventArgs e)
        {
            RequestClose();
        }

        /// <summary>
        /// While the engine is applying, a close request cancels the apply and
        /// waits for ApplyComplete; actually closing mid-apply would tear the
        /// BA down under the engine.
        /// </summary>
        public void RequestClose()
        {
            if (_model.IsWorking)
            {
                _closeIssued = true;
                _model.Cancel();
                CloseButton.IsEnabled = false;
                return;
            }
            Close();
        }

        // The BA calls this only after the operation has finished, including
        // a failed handoff before Detect began. That path has no ApplyComplete
        // event to release the usual close-while-working guard.
        public void FinishAndClose()
        {
            _finished = true;
            Close();
        }

        protected override void OnClosing(CancelEventArgs e)
        {
            if (!_finished && _model.IsWorking && !_closeIssued)
            {
                e.Cancel = true;
                RequestClose();
                return;
            }
            if (!_finished && _model.IsWorking && _closeIssued)
            {
                // Waiting for ApplyComplete after the cancel above.
                e.Cancel = true;
                return;
            }
            base.OnClosing(e);
        }
    }
}
