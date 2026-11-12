# CAF-DJ: voz do NVDA no fone da controladora.
#
# Enquanto o CAF-DJ estiver aberto e com a opcao "Voz do NVDA no fone" ligada, ele abre o canal
# \\.\pipe\CAF-DJ-voz. Este complemento manda para la todo som que o NVDA ia tocar (voz, bipes,
# sons) e, no computador, toca silencio do mesmo tamanho: assim o NVDA continua no mesmo ritmo
# (indices, leitura continua, cursor) e nada sai nas caixas de som.
#
# Seguranca: se o canal nao existe (CAF-DJ fechado ou opcao desligada), se ele fecha, ou se o
# CAF-DJ para de ler por mais de 1,5 s, o NVDA volta na hora a falar no computador.
#
# Mensagens (cabecalho de 20 bytes, little endian):
#   b"CDJA" + id do tocador + taxa + canais(16) + bits(16) + tamanho + PCM
#   b"CDJS" + id: parou (descarta o que ainda nao tocou)
#   b"CDJI" + id: fim da fala (o CAF-DJ volta a cortar o silencio do comeco da proxima)

import collections
import ctypes
import os
import struct
import threading
import time

import globalPluginHandler
import nvwave
from logHandler import log

PIPE = r"\\.\pipe\CAF-DJ-voz"
RETRY_SECONDS = 1.0
STALL_SECONDS = 1.5
STALL_BACKOFF = 5.0
MAX_PENDING = 4 << 20


class _Link:
	"""O canal com o CAF-DJ. A escrita fica numa linha propria: o NVDA nunca espera o CAF-DJ."""

	def __init__(self):
		self._lock = threading.Lock()
		self._wake = threading.Condition(self._lock)
		self._queue = collections.deque()
		self._pending = 0
		self._file = None
		self._lastTry = 0.0
		self._busySince = None
		self._running = True
		self._thread = threading.Thread(target=self._writer, name="cafdjFone", daemon=True)
		self._thread.start()

	def ready(self) -> bool:
		"""True quando o som deve ir para o CAF-DJ."""
		with self._lock:
			if self._file is not None:
				if self._busySince is not None and time.monotonic() - self._busySince > STALL_SECONDS:
					log.warning("CAF-DJ parou de ler a voz; o NVDA volta a falar no computador.")
					self._dropLocked(STALL_BACKOFF)
					return False
				return True
			now = time.monotonic()
			if now - self._lastTry < RETRY_SECONDS:
				return False
			self._lastTry = now
			try:
				# Sem criar nada: so abre o canal se o CAF-DJ estiver esperando.
				fd = os.open(PIPE, os.O_WRONLY | getattr(os, "O_BINARY", 0))
				self._file = os.fdopen(fd, "wb", buffering=0)
				log.info("CAF-DJ: voz do NVDA no fone da controladora.")
				return True
			except OSError:
				self._file = None
				return False

	def send(self, kind: bytes, player: int, rate=0, channels=0, bits=0, data=b"") -> bool:
		with self._lock:
			if self._file is None or self._pending > MAX_PENDING:
				return False
			head = struct.pack("<4sIIHHI", kind, player & 0xFFFFFFFF, rate, channels, bits, len(data))
			self._queue.append(head + data)
			self._pending += len(head) + len(data)
			if self._busySince is None:
				self._busySince = time.monotonic()
			self._wake.notify()
			return True

	def _dropLocked(self, backoff=0.0):
		f, self._file = self._file, None
		self._queue.clear()
		self._pending = 0
		self._busySince = None
		# Depois de um travamento, espera um pouco antes de tentar de novo (nada de vai e volta).
		self._lastTry = time.monotonic() + backoff
		if f is not None:
			# Uma escrita presa (CAF-DJ travado) e cancelada; fechar fica numa linha a parte,
			# para o NVDA nunca esperar.
			_cancelWrite(self._thread)
			threading.Thread(target=_closeQuietly, args=(f,), daemon=True).start()

	def _writer(self):
		while True:
			with self._lock:
				while self._running and not self._queue:
					self._busySince = None
					self._wake.wait()
				if not self._running:
					return
				f = self._file
				chunk = self._queue.popleft()
				self._pending -= len(chunk)
			if f is None:
				continue
			try:
				view = memoryview(chunk)
				while view:
					view = view[f.write(view) :]
				with self._lock:
					if self._file is f:
						self._busySince = time.monotonic() if self._queue else None
			except OSError:
				with self._lock:
					if self._file is f:
						log.info("CAF-DJ fechou o canal; o NVDA volta a falar no computador.")
						self._dropLocked()

	def close(self):
		with self._lock:
			self._running = False
			self._dropLocked()
			self._wake.notify()


def _cancelWrite(thread):
	try:
		kernel32 = ctypes.windll.kernel32
	except AttributeError:
		return  # fora do Windows (testes)
	THREAD_TERMINATE = 0x0001
	handle = kernel32.OpenThread(THREAD_TERMINATE, False, thread.native_id)
	if handle:
		kernel32.CancelSynchronousIo(handle)
		kernel32.CloseHandle(handle)


def _closeQuietly(f):
	try:
		f.close()
	except OSError:
		pass


_link = None
_originals = {}


def _bytesOf(data, size):
	if isinstance(data, (bytes, bytearray, memoryview)):
		return bytes(data) if size is None else bytes(data)[:size]
	ptr = data.value if isinstance(data, ctypes.c_void_p) else data
	if not ptr or not size:
		return b""
	return ctypes.string_at(ptr, size)


def _feed(self, data, size=None, onDone=None):
	link = _link
	if link is not None:
		try:
			if link.ready():
				pcm = _bytesOf(data, size)
				if pcm and link.send(b"CDJA", id(self), self.samplesPerSec, self.channels, self.bitsPerSample, pcm):
					# O NVDA corta o silencio do comeco da fala; aqui o silencio e de proposito.
					self.startTrimmingLeadingSilence(False)
					silence = (b"\x80" if self.bitsPerSample == 8 else b"\x00") * len(pcm)
					return _originals["feed"](self, silence, None, onDone)
		except Exception:
			log.error("cafdjFone: erro ao mandar a voz; segue no computador.", exc_info=True)
	return _originals["feed"](self, data, size, onDone)


def _stop(self):
	if _link is not None:
		_link.send(b"CDJS", id(self))
	return _originals["stop"](self)


def _idle(self):
	result = _originals["idle"](self)
	if _link is not None:
		_link.send(b"CDJI", id(self))
	return result


class GlobalPlugin(globalPluginHandler.GlobalPlugin):
	def __init__(self):
		super().__init__()
		global _link
		_link = _Link()
		for name, func in (("feed", _feed), ("stop", _stop), ("idle", _idle)):
			_originals[name] = getattr(nvwave.WavePlayer, name)
			setattr(nvwave.WavePlayer, name, func)

	def terminate(self):
		global _link
		# Outro complemento (o MallMuzik Headphone Cue, por exemplo) pode ter se instalado por cima:
		# so devolve o original se o que esta no NVDA ainda for nosso. E nao apaga os originais: se
		# alguem ainda chamar a nossa funcao, ela so repassa (sem _link, nada vai para o CAF-DJ).
		ours = {"feed": _feed, "stop": _stop, "idle": _idle}
		for name, func in _originals.items():
			if getattr(nvwave.WavePlayer, name, None) is ours[name]:
				setattr(nvwave.WavePlayer, name, func)
		if _link is not None:
			_link.close()
			_link = None
		super().terminate()
