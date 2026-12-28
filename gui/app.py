import sys
import os
import tarfile
import tempfile
import subprocess
from PyQt6.QtWidgets import (
    QApplication, QWidget, QVBoxLayout, QHBoxLayout, QLabel,
    QLineEdit, QPushButton, QListWidget, QListWidgetItem,
    QAbstractItemView, QFileDialog, QMessageBox, QProgressBar,
    QButtonGroup, QFrame
)
from PyQt6.QtCore import Qt, QThread, pyqtSignal
from PyQt6.QtGui import QPainter, QColor, QFont

CONTAINER_MAGIC = b"LZ2A"
CONTAINER_VERSION = 0x02
FLAG_PLAIN = 0x00
FLAG_ENCRYPTED = 0x01
HEADER_SIZE = 8
ARCHIVE_EXTS = (".lz2", ".lv2")


def normalize_path(path: str) -> str:
    return os.path.normcase(os.path.abspath(path))


def format_size(num_bytes: int) -> str:
    value = float(max(0, num_bytes))
    for unit in ("B", "KB", "MB", "GB", "TB"):
        if value < 1024.0 or unit == "TB":
            return f"{int(value)} B" if unit == "B" else f"{value:.1f} {unit}"
        value /= 1024.0
    return f"{value:.1f} TB"


def get_path_size(path: str) -> int:
    if os.path.isfile(path):
        try:
            return os.path.getsize(path)
        except OSError:
            return 0
    total = 0
    if os.path.isdir(path):
        for root, _, files in os.walk(path):
            for fname in files:
                fpath = os.path.join(root, fname)
                try:
                    total += os.path.getsize(fpath)
                except OSError:
                    pass
    return total


def detect_archive_type(path: str) -> str:
    """Detecta el tipo de archivo .lz2/.lv2 leyendo su cabecera de 8 bytes."""
    if not os.path.isfile(path):
        return "INVALID"
    try:
        size = os.path.getsize(path)
        with open(path, "rb") as f:
            header = f.read(HEADER_SIZE)
        if len(header) == HEADER_SIZE and header[:4] == CONTAINER_MAGIC and header[4] == CONTAINER_VERSION:
            if header[5] == FLAG_PLAIN:
                return "LZ2_PLAIN"
            if header[5] == FLAG_ENCRYPTED:
                return "LZ2_ENCRYPTED"
            return "INVALID"
        if size >= 514 and path.lower().endswith(ARCHIVE_EXTS):
            return "LEGACY_ENCRYPTED"
    except OSError:
        return "INVALID"
    return "INVALID"


def find_engine_executable() -> str:
    """Localiza archivero.exe junto al ejecutable empaquetado o en build/."""
    if getattr(sys, "frozen", False):
        base_dir = os.path.dirname(sys.executable)
        candidates = [
            os.path.join(base_dir, "archivero.exe"),
            os.path.join(base_dir, "_internal", "archivero.exe"),
        ]
    else:
        script_dir = os.path.dirname(os.path.abspath(__file__))
        project_root = os.path.dirname(script_dir)
        candidates = [
            os.path.join(project_root, "build", "archivero.exe"),
            os.path.join(project_root, "archivero.exe"),
            os.path.join(script_dir, "archivero.exe"),
        ]
    for path in candidates:
        if os.path.isfile(path):
            return path
    return candidates[0]


def subprocess_no_window_flags() -> int:
    if sys.platform == "win32":
        return getattr(subprocess, "CREATE_NO_WINDOW", 0x08000000)
    return 0


# ==========================================
# 1. Hilo de Trabajo Asíncrono
# ==========================================
class WorkerThread(QThread):
    status_changed = pyqtSignal(str)
    finished_ok = pyqtSignal(str, str)       # title, message
    finished_err = pyqtSignal(str, str)      # title, message

    def __init__(self, action: str, paths: list[str], target: str,
                 password: str = "", archive_type: str = "", parent=None):
        super().__init__(parent)
        self.action = action          # "compress", "encrypt", "decompress"
        self.paths = paths
        self.target = target          # archivo salida (.lz2) o carpeta destino
        self.password = password
        self.archive_type = archive_type

    def run(self):
        engine_exe = find_engine_executable()
        if not os.path.isfile(engine_exe):
            self.finished_err.emit(
                "Motor C++ no encontrado",
                f"No se encontró el motor de compresión en:\n{engine_exe}"
            )
            return

        engine_dir = os.path.dirname(engine_exe)
        if self.action in ("compress", "encrypt"):
            self._run_pack(engine_exe, engine_dir)
        elif self.action == "decompress":
            self._run_unpack(engine_exe, engine_dir)

    def _run_pack(self, engine_exe: str, engine_dir: str):
        temp_fd, temp_tar = tempfile.mkstemp(prefix="archivero2a_", suffix=".tar")
        os.close(temp_fd)
        try:
            self.status_changed.emit("Empaquetando archivos y carpetas...")
            total_orig = 0
            with tarfile.open(temp_tar, "w") as tar:
                for abs_path in self.paths:
                    arcname = os.path.basename(abs_path.rstrip("\\/"))
                    if not arcname:
                        arcname = "carpeta"
                    total_orig += get_path_size(abs_path)
                    tar.add(abs_path, arcname=arcname)

            if self.action == "compress":
                self.status_changed.emit("Comprimiendo con algoritmo 2-ádico...")
                cmd = [engine_exe, "--compress", temp_tar, self.target]
            else:
                self.status_changed.emit("Comprimiendo y cifrando (doble capa ABC)...")
                cmd = [engine_exe, "--encrypt", temp_tar, self.target, self.password]

            result = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                cwd=engine_dir,
                creationflags=subprocess_no_window_flags(),
            )

            if result.returncode == 0:
                out_size = os.path.getsize(self.target) if os.path.isfile(self.target) else 0
                if total_orig > 0:
                    ratio = (1.0 - (out_size / total_orig)) * 100.0
                    if ratio >= 0:
                        savings_line = f"Ahorro: {ratio:.1f}% ({format_size(total_orig)} → {format_size(out_size)})"
                    else:
                        savings_line = (
                            f"Tamaño: {format_size(total_orig)} → {format_size(out_size)} "
                            f"(+{abs(ratio):.1f}%, datos con alta entropía o ya comprimidos)"
                        )
                else:
                    savings_line = f"Tamaño final: {format_size(out_size)}"

                mode_txt = "comprimido" if self.action == "compress" else "comprimido y cifrado (doble capa)"
                self.finished_ok.emit(
                    "¡Operación completada!",
                    f"Archivo {mode_txt} generado en:\n{self.target}\n\n{savings_line}"
                )
            else:
                err_detail = (result.stderr or result.stdout or "Error desconocido").strip()
                self.finished_err.emit(
                    "Error en el motor C++",
                    f"No se pudo completar la operación:\n{err_detail}"
                )
        except Exception as exc:
            self.finished_err.emit("Error inesperado", f"Ocurrió un fallo al procesar los archivos:\n{exc}")
        finally:
            if os.path.exists(temp_tar):
                try:
                    os.remove(temp_tar)
                except OSError:
                    pass

    def _run_unpack(self, engine_exe: str, engine_dir: str):
        archive_path = self.paths[0]
        dest_dir = self.target
        temp_fd, temp_tar = tempfile.mkstemp(prefix="archivero2a_unp_", suffix=".tar")
        os.close(temp_fd)
        try:
            if self.archive_type == "LZ2_PLAIN":
                self.status_changed.emit("Descomprimiendo flujo 2-ádico...")
                cmd = [engine_exe, "--decompress", archive_path, temp_tar]
            else:
                self.status_changed.emit("Descifrando doble capa y verificando clave...")
                cmd = [engine_exe, "--decompress", archive_path, temp_tar, self.password]

            result = subprocess.run(
                cmd,
                capture_output=True,
                text=True,
                cwd=engine_dir,
                creationflags=subprocess_no_window_flags(),
            )

            if result.returncode == 0:
                self.status_changed.emit("Extrayendo archivos originales...")
                os.makedirs(dest_dir, exist_ok=True)
                with tarfile.open(temp_tar, "r") as tar:
                    tar.extractall(path=dest_dir, filter="data")
                self.finished_ok.emit(
                    "¡Extracción exitosa!",
                    f"Contenido recuperado en:\n{dest_dir}"
                )
            elif result.returncode == 2:
                self.finished_err.emit(
                    "Acceso Denegado",
                    "Contraseña incorrecta o archivo cifrado corrupto.\n"
                    "No se pudo validar el escudo 2-ádico."
                )
            else:
                err_detail = (result.stderr or result.stdout or "Archivo inválido o corrupto.").strip()
                self.finished_err.emit("Error al extraer", err_detail)
        except Exception as exc:
            self.finished_err.emit("Error inesperado", f"No se pudo extraer el archivo:\n{exc}")
        finally:
            if os.path.exists(temp_tar):
                try:
                    os.remove(temp_tar)
                except OSError:
                    pass


# ==========================================
# 2. Componente Drag & Drop mejorado
# ==========================================
class DropListWidget(QListWidget):
    files_changed = pyqtSignal()

    def __init__(self):
        super().__init__()
        self.setAcceptDrops(True)
        self.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self._dragging = False
        self._known_paths: set[str] = set()
        self._apply_border(False)

    def _apply_border(self, active: bool):
        if active:
            self.setStyleSheet(
                "QListWidget { background-color: #233042; border: 2px dashed #4FC3F7; "
                "border-radius: 10px; padding: 8px; font-size: 13px; color: #FFFFFF; }"
            )
        else:
            self.setStyleSheet(
                "QListWidget { background-color: #262930; border: 1.5px dashed #4D5566; "
                "border-radius: 10px; padding: 8px; font-size: 13px; color: #E2E6ED; }"
                "QListWidget::item { padding: 6px 8px; border-radius: 6px; margin: 1px 0; }"
                "QListWidget::item:selected { background-color: #364B68; color: #FFFFFF; }"
                "QListWidget::item:hover { background-color: #303540; }"
            )

    def add_paths(self, paths: list[str]) -> int:
        added = 0
        for raw in paths:
            if not raw:
                continue
            abs_path = os.path.abspath(raw)
            if not os.path.exists(abs_path):
                continue
            norm = normalize_path(abs_path)
            if norm in self._known_paths:
                continue
            self._known_paths.add(norm)

            name = os.path.basename(abs_path.rstrip("\\/")) or abs_path
            is_dir = os.path.isdir(abs_path)
            size_bytes = get_path_size(abs_path)
            size_str = format_size(size_bytes)

            if is_dir:
                icon = "📁"
                tag = "carpeta"
            elif abs_path.lower().endswith(ARCHIVE_EXTS):
                atype = detect_archive_type(abs_path)
                if atype == "LZ2_PLAIN":
                    icon = "📦"
                    tag = "comprimido .lz2"
                elif atype in ("LZ2_ENCRYPTED", "LEGACY_ENCRYPTED"):
                    icon = "🔒"
                    tag = "cifrado"
                else:
                    icon = "📄"
                    tag = "archivo"
            else:
                icon = "📄"
                tag = "archivo"

            item = QListWidgetItem(f"{icon}  {name}   ·   {size_str}")
            item.setData(Qt.ItemDataRole.UserRole, abs_path)
            item.setData(Qt.ItemDataRole.UserRole + 1, is_dir)
            item.setData(Qt.ItemDataRole.UserRole + 2, size_bytes)
            item.setToolTip(f"{abs_path}\nTipo: {tag} | Tamaño: {size_str}")
            self.addItem(item)
            added += 1

        if added > 0:
            self.files_changed.emit()
        return added

    def get_all_paths(self) -> list[str]:
        return [self.item(i).data(Qt.ItemDataRole.UserRole) for i in range(self.count())]

    def get_summary(self) -> tuple[int, int, int]:
        files = 0
        dirs = 0
        total_bytes = 0
        for i in range(self.count()):
            item = self.item(i)
            if item.data(Qt.ItemDataRole.UserRole + 1):
                dirs += 1
            else:
                files += 1
            total_bytes += int(item.data(Qt.ItemDataRole.UserRole + 2) or 0)
        return files, dirs, total_bytes

    def remove_selected(self):
        selected = self.selectedItems()
        if not selected:
            return
        for item in selected:
            path = item.data(Qt.ItemDataRole.UserRole)
            self._known_paths.discard(normalize_path(path))
            self.takeItem(self.row(item))
        self.files_changed.emit()

    def clear_all(self):
        self._known_paths.clear()
        self.clear()
        self.files_changed.emit()

    def dragEnterEvent(self, event):
        if event.mimeData().hasUrls():
            self._dragging = True
            self._apply_border(True)
            event.acceptProposedAction()
        else:
            event.ignore()

    def dragMoveEvent(self, event):
        if event.mimeData().hasUrls():
            event.setDropAction(Qt.DropAction.CopyAction)
            event.accept()
        else:
            event.ignore()

    def dragLeaveEvent(self, event):
        self._dragging = False
        self._apply_border(False)
        super().dragLeaveEvent(event)

    def dropEvent(self, event):
        self._dragging = False
        self._apply_border(False)
        if event.mimeData().hasUrls():
            paths = [u.toLocalFile() for u in event.mimeData().urls() if u.isLocalFile()]
            self.add_paths(paths)
            event.acceptProposedAction()
        else:
            event.ignore()

    def keyPressEvent(self, event):
        if event.key() == Qt.Key.Key_Delete:
            self.remove_selected()
        else:
            super().keyPressEvent(event)

    def paintEvent(self, event):
        super().paintEvent(event)
        if self.count() == 0:
            painter = QPainter(self.viewport())
            painter.setPen(QColor("#8E96A4"))
            font = QFont("Segoe UI", 10)
            painter.setFont(font)
            text = (
                "📂 Arrastra archivos o carpetas completas aquí\n\n"
                "También puedes arrastrar un archivo .lz2 o .lv2 para extraerlo"
            )
            painter.drawText(self.viewport().rect(), Qt.AlignmentFlag.AlignCenter, text)


# ==========================================
# 3. Ventana Principal
# ==========================================
class ArchiveroGUI(QWidget):
    def __init__(self):
        super().__init__()
        self.mode = "compress"   # "compress" o "encrypt"
        self.detected_archive_type: str | None = None
        self.worker: WorkerThread | None = None
        self.initUI()

    def initUI(self):
        self.setWindowTitle("Archivero 2-Ádico v2.0")
        self.setMinimumSize(500, 650)
        self.resize(520, 680)

        self.setStyleSheet("""
            QWidget {
                background-color: #1A1D23;
                color: #E6E9EF;
                font-family: 'Segoe UI', Arial, sans-serif;
            }
            QLabel#titleLabel {
                font-size: 19px;
                font-weight: bold;
                color: #F4F6FA;
                padding: 0;
            }
            QLabel#subtitleLabel {
                font-size: 12px;
                color: #939CAD;
                padding-bottom: 6px;
            }
            QLabel#summaryLabel {
                font-size: 12px;
                color: #9CA6B8;
                padding-top: 2px;
            }
            QLabel#statusLabel {
                font-size: 12px;
                color: #7CC4FA;
            }
            QFrame#modeFrame {
                background-color: #242832;
                border-radius: 10px;
                padding: 3px;
            }
            QPushButton#modeBtn {
                background-color: transparent;
                color: #A6B0C2;
                border: none;
                border-radius: 8px;
                padding: 10px 12px;
                font-size: 13px;
                font-weight: bold;
            }
            QPushButton#modeBtn:hover {
                color: #FFFFFF;
                background-color: #2E3442;
            }
            QPushButton#modeBtn:checked {
                background-color: #2B6CB0;
                color: #FFFFFF;
            }
            QPushButton#modeBtnEncrypt {
                background-color: transparent;
                color: #A6B0C2;
                border: none;
                border-radius: 8px;
                padding: 10px 12px;
                font-size: 13px;
                font-weight: bold;
            }
            QPushButton#modeBtnEncrypt:hover {
                color: #FFFFFF;
                background-color: #2E3442;
            }
            QPushButton#modeBtnEncrypt:checked {
                background-color: #1F7A5C;
                color: #FFFFFF;
            }
            QPushButton#toolBtn {
                background-color: #282D37;
                color: #D7DCE5;
                border: 1px solid #3C4352;
                border-radius: 6px;
                padding: 6px 10px;
                font-size: 12px;
            }
            QPushButton#toolBtn:hover { background-color: #343A47; }
            QPushButton#dangerBtn {
                background-color: #3B2326;
                color: #F2C4C4;
                border: 1px solid #5E3035;
                border-radius: 6px;
                padding: 6px 10px;
                font-size: 12px;
            }
            QPushButton#dangerBtn:hover { background-color: #542B30; }
            QLineEdit {
                background-color: #262930;
                border: 1px solid #3E4554;
                border-radius: 8px;
                padding: 10px 12px;
                font-size: 13px;
                color: #FFFFFF;
            }
            QLineEdit:focus { border: 1px solid #4FC3F7; }
            QPushButton#eyeBtn {
                background-color: #262930;
                border: 1px solid #3E4554;
                border-radius: 8px;
                padding: 8px 12px;
                font-size: 14px;
            }
            QPushButton#eyeBtn:hover { background-color: #323744; }
            QPushButton#primaryBtn {
                background-color: #2B6CB0;
                color: #FFFFFF;
                border: none;
                border-radius: 8px;
                padding: 12px;
                font-size: 14px;
                font-weight: bold;
            }
            QPushButton#primaryBtn:hover { background-color: #357EC7; }
            QPushButton#primaryBtn:disabled { background-color: #364152; color: #8A95A8; }
            QPushButton#secondaryBtn {
                background-color: #2C323E;
                color: #E6E9EF;
                border: 1px solid #465063;
                border-radius: 8px;
                padding: 11px;
                font-size: 13px;
                font-weight: bold;
            }
            QPushButton#secondaryBtn:hover { background-color: #384050; }
            QPushButton#secondaryBtn:disabled { background-color: #242830; color: #6B7485; }
            QProgressBar {
                background-color: #242832;
                border: none;
                border-radius: 4px;
                height: 6px;
            }
            QProgressBar::chunk {
                background-color: #4FC3F7;
                border-radius: 4px;
            }
        """)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(24, 20, 24, 20)
        layout.setSpacing(10)

        # Encabezado
        title = QLabel("🛡️ Archivero 2-Ádico")
        title.setObjectName("titleLabel")
        title.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(title)

        subtitle = QLabel("Compresión LZ77 + Huffman en ℤ₂ con cifrado opcional de doble capa")
        subtitle.setObjectName("subtitleLabel")
        subtitle.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(subtitle)

        # Selector de modo segmentado
        mode_frame = QFrame()
        mode_frame.setObjectName("modeFrame")
        mode_layout = QHBoxLayout(mode_frame)
        mode_layout.setContentsMargins(4, 4, 4, 4)
        mode_layout.setSpacing(4)

        self.btn_mode_compress = QPushButton("📦 Solo Comprimir")
        self.btn_mode_compress.setObjectName("modeBtn")
        self.btn_mode_compress.setCheckable(True)
        self.btn_mode_compress.setChecked(True)
        self.btn_mode_compress.setCursor(Qt.CursorShape.PointingHandCursor)

        self.btn_mode_encrypt = QPushButton("🛡️ Comprimir y Cifrar")
        self.btn_mode_encrypt.setObjectName("modeBtnEncrypt")
        self.btn_mode_encrypt.setCheckable(True)
        self.btn_mode_encrypt.setCursor(Qt.CursorShape.PointingHandCursor)

        self.mode_group = QButtonGroup(self)
        self.mode_group.setExclusive(True)
        self.mode_group.addButton(self.btn_mode_compress)
        self.mode_group.addButton(self.btn_mode_encrypt)
        self.btn_mode_compress.clicked.connect(lambda: self.set_mode("compress"))
        self.btn_mode_encrypt.clicked.connect(lambda: self.set_mode("encrypt"))

        mode_layout.addWidget(self.btn_mode_compress)
        mode_layout.addWidget(self.btn_mode_encrypt)
        layout.addWidget(mode_frame)

        # Barra de herramientas sobre la lista
        toolbar = QHBoxLayout()
        toolbar.setSpacing(6)

        self.btn_add_files = QPushButton("📄 + Archivos")
        self.btn_add_files.setObjectName("toolBtn")
        self.btn_add_files.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_add_files.clicked.connect(self.add_files_dialog)

        self.btn_add_folder = QPushButton("📁 + Carpeta")
        self.btn_add_folder.setObjectName("toolBtn")
        self.btn_add_folder.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_add_folder.clicked.connect(self.add_folder_dialog)

        self.btn_remove = QPushButton("❌ Quitar")
        self.btn_remove.setObjectName("dangerBtn")
        self.btn_remove.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_remove.setToolTip("Quita los elementos seleccionados (Supr)")

        self.btn_clear = QPushButton("🧹 Limpiar")
        self.btn_clear.setObjectName("toolBtn")
        self.btn_clear.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_clear.setToolTip("Vacía toda la lista")

        toolbar.addWidget(self.btn_add_files)
        toolbar.addWidget(self.btn_add_folder)
        toolbar.addStretch()
        toolbar.addWidget(self.btn_remove)
        toolbar.addWidget(self.btn_clear)
        layout.addLayout(toolbar)

        # Lista Drag & Drop
        self.file_list = DropListWidget()
        self.file_list.files_changed.connect(self.update_context)
        self.btn_remove.clicked.connect(self.file_list.remove_selected)
        self.btn_clear.clicked.connect(self.file_list.clear_all)
        layout.addWidget(self.file_list, stretch=1)

        # Resumen de elementos
        self.summary_label = QLabel("Sin elementos seleccionados")
        self.summary_label.setObjectName("summaryLabel")
        layout.addWidget(self.summary_label)

        # Banner contextual de auto-detección de archivos .lz2/.lv2
        self.detect_banner = QLabel("")
        self.detect_banner.setWordWrap(True)
        self.detect_banner.setVisible(False)
        self.detect_banner.setStyleSheet(
            "background-color: #233042; color: #90CDF4; border: 1px solid #355275; "
            "border-radius: 8px; padding: 8px 10px; font-size: 12px;"
        )
        layout.addWidget(self.detect_banner)

        # Contenedor de contraseña (se muestra en modo cifrado o al detectar .lz2/.lv2 cifrado)
        self.password_container = QWidget()
        pw_layout = QHBoxLayout(self.password_container)
        pw_layout.setContentsMargins(0, 4, 0, 4)
        pw_layout.setSpacing(6)

        self.password_input = QLineEdit()
        self.password_input.setEchoMode(QLineEdit.EchoMode.Password)
        self.password_input.setPlaceholderText("Ingresa tu contraseña maestra...")

        self.btn_toggle_pw = QPushButton("👁")
        self.btn_toggle_pw.setObjectName("eyeBtn")
        self.btn_toggle_pw.setCheckable(True)
        self.btn_toggle_pw.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_toggle_pw.setToolTip("Mostrar / ocultar contraseña")
        self.btn_toggle_pw.toggled.connect(self.toggle_password_visibility)

        pw_layout.addWidget(self.password_input, stretch=1)
        pw_layout.addWidget(self.btn_toggle_pw)
        layout.addWidget(self.password_container)

        # Progreso y estado
        self.status_label = QLabel("")
        self.status_label.setObjectName("statusLabel")
        self.status_label.setVisible(False)
        layout.addWidget(self.status_label)

        self.progress_bar = QProgressBar()
        self.progress_bar.setRange(0, 0)  # indeterminada
        self.progress_bar.setTextVisible(False)
        self.progress_bar.setVisible(False)
        layout.addWidget(self.progress_bar)

        # Botones de acción
        self.btn_primary = QPushButton("📦 Comprimir (.lz2)")
        self.btn_primary.setObjectName("primaryBtn")
        self.btn_primary.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_primary.clicked.connect(self.run_pack_action)

        self.btn_extract = QPushButton("📂 Extraer Archivo")
        self.btn_extract.setObjectName("secondaryBtn")
        self.btn_extract.setCursor(Qt.CursorShape.PointingHandCursor)
        self.btn_extract.clicked.connect(self.run_extract_action)

        layout.addWidget(self.btn_primary)
        layout.addWidget(self.btn_extract)

        self.set_mode("compress")

    def toggle_password_visibility(self, visible: bool):
        self.password_input.setEchoMode(
            QLineEdit.EchoMode.Normal if visible else QLineEdit.EchoMode.Password
        )
        self.btn_toggle_pw.setText("🙈" if visible else "👁")

    def set_mode(self, mode: str):
        self.mode = mode
        if mode == "compress":
            self.btn_mode_compress.setChecked(True)
            self.btn_primary.setText("📦 Comprimir (.lz2)")
            self.btn_primary.setStyleSheet(
                "QPushButton { background-color: #2B6CB0; color: #FFFFFF; border: none; "
                "border-radius: 8px; padding: 12px; font-size: 14px; font-weight: bold; }"
                "QPushButton:hover { background-color: #357EC7; }"
                "QPushButton:disabled { background-color: #364152; color: #8A95A8; }"
            )
        else:
            self.btn_mode_encrypt.setChecked(True)
            self.btn_primary.setText("🛡️ Comprimir y Cifrar (.lz2)")
            self.btn_primary.setStyleSheet(
                "QPushButton { background-color: #1F7A5C; color: #FFFFFF; border: none; "
                "border-radius: 8px; padding: 12px; font-size: 14px; font-weight: bold; }"
                "QPushButton:hover { background-color: #26936F; }"
                "QPushButton:disabled { background-color: #2E403B; color: #8AA199; }"
            )
        self.update_context()

    def update_context(self):
        files, dirs, total_bytes = self.file_list.get_summary()
        total = files + dirs
        if total == 0:
            self.summary_label.setText("Sin elementos seleccionados")
        else:
            parts = []
            if dirs:
                parts.append(f"{dirs} carpeta" if dirs == 1 else f"{dirs} carpetas")
            if files:
                parts.append(f"{files} archivo" if files == 1 else f"{files} archivos")
            detail = ", ".join(parts)
            self.summary_label.setText(f"{total} elemento(s) ({detail}) · {format_size(total_bytes)}")

        # Auto-detección cuando hay exactamente 1 archivo .lz2/.lv2 en la lista
        self.detected_archive_type = None
        needs_pw_for_extract = False
        if total == 1 and dirs == 0:
            only_path = self.file_list.get_all_paths()[0]
            if only_path.lower().endswith(ARCHIVE_EXTS):
                atype = detect_archive_type(only_path)
                self.detected_archive_type = atype
                if atype == "LZ2_PLAIN":
                    self.detect_banner.setText(
                        "📦 Archivo .lz2 solo comprimido detectado — listo para extraer sin contraseña."
                    )
                    self.detect_banner.setStyleSheet(
                        "background-color: #1F2E3D; color: #90CDF4; border: 1px solid #35587A; "
                        "border-radius: 8px; padding: 8px 10px; font-size: 12px;"
                    )
                    self.detect_banner.setVisible(True)
                elif atype == "LZ2_ENCRYPTED":
                    self.detect_banner.setText(
                        "🔒 Archivo .lz2 cifrado (doble capa ABC) detectado — ingresa tu contraseña para extraer."
                    )
                    self.detect_banner.setStyleSheet(
                        "background-color: #1C312B; color: #9AE6B4; border: 1px solid #2F6F56; "
                        "border-radius: 8px; padding: 8px 10px; font-size: 12px;"
                    )
                    self.detect_banner.setVisible(True)
                    needs_pw_for_extract = True
                elif atype == "LEGACY_ENCRYPTED":
                    self.detect_banner.setText(
                        "🔒 Archivo legacy v1 detectado — ingresa tu contraseña para extraer."
                    )
                    self.detect_banner.setStyleSheet(
                        "background-color: #362C1E; color: #FBD38D; border: 1px solid #745A2D; "
                        "border-radius: 8px; padding: 8px 10px; font-size: 12px;"
                    )
                    self.detect_banner.setVisible(True)
                    needs_pw_for_extract = True
                else:
                    self.detect_banner.setVisible(False)
            else:
                self.detect_banner.setVisible(False)
        else:
            self.detect_banner.setVisible(False)

        show_pw = (self.mode == "encrypt") or needs_pw_for_extract
        self.password_container.setVisible(show_pw)

    def add_files_dialog(self):
        archivos, _ = QFileDialog.getOpenFileNames(
            self, "Seleccionar archivos", "", "Todos los archivos (*.*)"
        )
        if archivos:
            self.file_list.add_paths(archivos)

    def add_folder_dialog(self):
        carpeta = QFileDialog.getExistingDirectory(self, "Seleccionar carpeta")
        if carpeta:
            self.file_list.add_paths([carpeta])

    def _set_busy(self, busy: bool, status_text: str = ""):
        self.btn_primary.setEnabled(not busy)
        self.btn_extract.setEnabled(not busy)
        self.btn_add_files.setEnabled(not busy)
        self.btn_add_folder.setEnabled(not busy)
        self.btn_remove.setEnabled(not busy)
        self.btn_clear.setEnabled(not busy)
        self.btn_mode_compress.setEnabled(not busy)
        self.btn_mode_encrypt.setEnabled(not busy)
        self.file_list.setEnabled(not busy)
        self.password_input.setEnabled(not busy)
        self.progress_bar.setVisible(busy)
        self.status_label.setVisible(busy)
        if busy:
            self.status_label.setText(status_text)

    def _suggest_output_name(self, paths: list[str]) -> str:
        if len(paths) == 1:
            base = os.path.basename(paths[0].rstrip("\\/"))
            stem = os.path.splitext(base)[0] if os.path.isfile(paths[0]) else base
            return f"{stem}.lz2"
        return "respaldo.lz2"

    def run_pack_action(self):
        paths = self.file_list.get_all_paths()
        if not paths:
            QMessageBox.warning(self, "Sin archivos", "Arrastra al menos un archivo o carpeta para continuar.")
            return

        password = self.password_input.text()
        if self.mode == "encrypt" and not password:
            QMessageBox.warning(self, "Contraseña requerida", "Ingresa una contraseña maestra para cifrar.")
            self.password_input.setFocus()
            return

        title = "Guardar archivo comprimido" if self.mode == "compress" else "Guardar archivo cifrado"
        default_name = self._suggest_output_name(paths)
        output_path, _ = QFileDialog.getSaveFileName(
            self, title, default_name, "Archivos LZ2 (*.lz2)"
        )
        if not output_path:
            return
        if not output_path.lower().endswith(".lz2"):
            output_path += ".lz2"

        self._set_busy(True, "Preparando archivos...")
        self.worker = WorkerThread(self.mode, paths, output_path, password=password, parent=self)
        self.worker.status_changed.connect(self.status_label.setText)
        self.worker.finished_ok.connect(self._on_worker_ok)
        self.worker.finished_err.connect(self._on_worker_err)
        self.worker.start()

    def run_extract_action(self):
        paths = self.file_list.get_all_paths()
        if len(paths) != 1 or not os.path.isfile(paths[0]):
            QMessageBox.warning(
                self,
                "Selecciona un archivo",
                "Por favor deja únicamente UN archivo (.lz2 o .lv2) en la lista para extraer."
            )
            return

        archive_path = paths[0]
        atype = detect_archive_type(archive_path)

        if not archive_path.lower().endswith(ARCHIVE_EXTS) and atype == "INVALID":
            resp = QMessageBox.question(
                self,
                "Formato inusual",
                "El archivo no tiene extensión .lz2 ni .lv2 y no coincide con la cabecera v2.\n"
                "¿Intentar extraer como archivo legacy cifrado?",
                QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No,
            )
            if resp == QMessageBox.StandardButton.No:
                return
            atype = "LEGACY_ENCRYPTED"

        password = ""
        if atype in ("LZ2_ENCRYPTED", "LEGACY_ENCRYPTED"):
            if not self.password_container.isVisible():
                self.password_container.setVisible(True)
            password = self.password_input.text()
            if not password:
                QMessageBox.warning(
                    self,
                    "Contraseña requerida",
                    "Este archivo está cifrado. Ingresa tu contraseña maestra y vuelve a pulsar Extraer."
                )
                self.password_input.setFocus()
                return

        parent_dir = os.path.dirname(archive_path)
        stem = os.path.splitext(os.path.basename(archive_path))[0]
        dest_dir = os.path.join(parent_dir, stem)

        self._set_busy(True, "Iniciando extracción...")
        self.worker = WorkerThread(
            "decompress", [archive_path], dest_dir,
            password=password, archive_type=atype, parent=self
        )
        self.worker.status_changed.connect(self.status_label.setText)
        self.worker.finished_ok.connect(self._on_worker_ok)
        self.worker.finished_err.connect(self._on_worker_err)
        self.worker.start()

    def _on_worker_ok(self, title: str, message: str):
        self._set_busy(False)
        QMessageBox.information(self, title, message)
        self.file_list.clear_all()
        self.password_input.clear()

    def _on_worker_err(self, title: str, message: str):
        self._set_busy(False)
        QMessageBox.critical(self, title, message)


def main():
    app = QApplication(sys.argv)
    window = ArchiveroGUI()
    if len(sys.argv) > 1:
        window.file_list.add_paths(sys.argv[1:])
    window.show()
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
