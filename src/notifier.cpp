#include "notifier.hpp"

#include <utility>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QTimer>
#include <QVariantMap>

namespace {
const auto Service = QStringLiteral("org.freedesktop.Notifications");
const auto Path = QStringLiteral("/org/freedesktop/Notifications");
const auto Interface = QStringLiteral("org.freedesktop.Notifications");
const auto AppId = QStringLiteral("io.github.eppic.dux-console");
const auto PasswordKey = QStringLiteral("password"); // those of programs contain a line break
const auto StatusKey = QStringLiteral("status");
constexpr int DoubleMs = 2000;
constexpr int MaxSummary = 100;
constexpr int MaxBody = 300;
constexpr int MaxPerTab = 20;
constexpr int PauseMs = 1000;

// Characters that change the direction of the text around them.
bool turnsText(QChar c) {
	return c == QChar(0x061c) || c == QChar(0x200e) || c == QChar(0x200f) || (c >= QChar(0x202a) && c <= QChar(0x202e)) || (c >= QChar(0x2066) && c <= QChar(0x2069));
}

// Without control characters but line breaks, and not longer than `max`.
QString printable(QString text, int max) {
	text.removeIf([](QChar c) { return (c.category() == QChar::Other_Control && c != '\n') || turnsText(c); });
	return text.size() > max ? text.left(max - 1) + QChar(0x2026) : text;
}
} // namespace

Notifier::Notifier(QObject* parent): QObject(parent) {
	this->mClock.start();
	auto bus = QDBusConnection::sessionBus();
	if (!bus.isConnected()) return;
	bus.connect(Service, Path, Interface, QStringLiteral("ActionInvoked"), this, SLOT(onActionInvoked(uint, QString)));
	bus.connect(Service, Path, Interface, QStringLiteral("ActivationToken"), this, SLOT(onActivationToken(uint, QString)));
	bus.connect(Service, Path, Interface, QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint, uint)));
}

// Nobody would answer a click any more.
Notifier::~Notifier() {
	for (auto it = this->mShown.keyBegin(); it != this->mShown.keyEnd(); ++it) closeId(*it);
}

void Notifier::showCommand(int tabId, const QString& summary, const QString& body) { this->send(tabId, {}, {summary, body}); }

void Notifier::showPassword(int tabId, const QString& summary, const QString& body) { this->send(tabId, PasswordKey, {summary, body}); }

void Notifier::closePassword(int tabId) {
	this->closeWhere([&](const Entry& e) { return e.tabId == tabId && e.key == PasswordKey; });
}

void Notifier::showStatus(int tabId, const QString& summary, const QString& body) {
	if (!body.isEmpty()) {
		if (const auto flow = this->mFlows.find(tabId); flow != this->mFlows.end()) flow->waiting.reset();
		const auto since = this->mClock.elapsed() - DoubleMs;
		this->closeWhere([&](const Entry& e) { return e.tabId == tabId && e.key.contains('\n') && e.time >= since; });
	}
	this->send(tabId, StatusKey, {summary, body});
}

void Notifier::closeStatus(int tabId) {
	this->closeWhere([&](const Entry& e) { return e.tabId == tabId && e.key == StatusKey; });
}

void Notifier::showProgram(int tabId, const QString& summary, const QString& body) {
	const Text text {printable(summary, MaxSummary), printable(body, MaxBody)};
	auto& flow = this->mFlows[tabId];
	if (flow.pause) {
		flow.waiting = text;
		return;
	}
	flow.pause = new QTimer(this);
	flow.pause->setInterval(PauseMs);
	QObject::connect(flow.pause, &QTimer::timeout, this, [this, tabId] {
		auto& flow = this->mFlows[tabId];
		if (const auto next = std::exchange(flow.waiting, std::nullopt)) {
			this->send(tabId, next->summary + '\n' + next->body, *next);
			return;
		}
		flow.pause->deleteLater();
		this->mFlows.remove(tabId);
	});
	flow.pause->start();
	this->send(tabId, text.summary + '\n' + text.body, text);
}

void Notifier::send(int tabId, const QString& key, const Text& text) {
	auto bus = QDBusConnection::sessionBus();
	if (!bus.isConnected()) return;
	const auto same = [&](const Entry& e) { return e.tabId == tabId && e.key == key; };
	uint replaces = 0;
	for (auto it = this->mShown.cbegin(); it != this->mShown.cend(); ++it) {
		if (same(*it)) replaces = it.key();
	}
	this->mCalls.removeIf([&](const auto& it) { return same(it.value()); });
	if (!replaces) this->dropOldest(tabId);

	auto call = QDBusMessage::createMethodCall(Service, Path, Interface, QStringLiteral("Notify"));
	const QVariantMap hints {{QStringLiteral("desktop-entry"), AppId}};
	// The body is markup by the specification.
	call << QStringLiteral("Console") << replaces << AppId << printable(text.summary, MaxSummary) << printable(text.body, MaxBody).toHtmlEscaped()
	     << QStringList {QStringLiteral("default"), QStringLiteral("Open")} << hints << -1;

	const Entry entry {tabId, key, this->mNextNumber++, this->mClock.elapsed()};
	this->mCalls[entry.number] = entry;
	auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
	QObject::connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, entry] {
		watcher->deleteLater();
		const QDBusPendingReply<uint> reply = *watcher;
		const bool wanted = this->mCalls.remove(entry.number);
		if (!reply.isValid()) {
			qWarning().noquote() << "Cannot show a notification:" << reply.error().message();
			return;
		}
		if (wanted) this->mShown[reply.value()] = entry;
		// Closed or replaced before the server told its id, unless a newer one took that over.
		else if (!this->mShown.contains(reply.value())) closeId(reply.value());
	});
}

void Notifier::dropOldest(int tabId) {
	uint oldest = 0;
	int count = 0;
	for (auto it = this->mShown.cbegin(); it != this->mShown.cend(); ++it) {
		if (it->tabId != tabId) continue;
		count++;
		if (!oldest || it->number < this->mShown[oldest].number) oldest = it.key();
	}
	if (count < MaxPerTab) return;
	this->mShown.remove(oldest);
	closeId(oldest);
}

void Notifier::close(int tabId) {
	if (const auto flow = this->mFlows.find(tabId); flow != this->mFlows.end()) flow->waiting.reset();
	this->closeWhere([&](const Entry& e) { return e.tabId == tabId; });
}

void Notifier::closeWhere(const std::function<bool(const Entry&)>& matches) {
	this->mCalls.removeIf([&](const auto& it) { return matches(it.value()); });
	this->mShown.removeIf([&](const auto& it) {
		if (!matches(it.value())) return false;
		closeId(it.key());
		return true;
	});
}

void Notifier::closeId(uint id) {
	auto call = QDBusMessage::createMethodCall(Service, Path, Interface, QStringLiteral("CloseNotification"));
	call << id;
	QDBusConnection::sessionBus().call(call, QDBus::NoBlock);
}

// The signals tell of every program's notifications.
void Notifier::onActivationToken(uint id, const QString& token) {
	if (this->mShown.contains(id)) this->mTokens[id] = token;
}

void Notifier::onActionInvoked(uint id, const QString& /*action*/) {
	const auto it = this->mShown.constFind(id);
	if (it != this->mShown.cend()) emit this->activated(it->tabId, this->mTokens.take(id));
}

void Notifier::onClosed(uint id, uint /*reason*/) {
	this->mTokens.remove(id);
	this->mShown.remove(id);
}
