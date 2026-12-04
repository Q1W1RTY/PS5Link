#include "jsonrequester.h"
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#ifdef _WIN32
#include <chiaki/sock.h>
#include <QMetaObject>
#include <QPointer>
#include <QThread>
#include <cstdlib>
#endif

namespace {
constexpr int kRequestTimeoutMs = 10000;

#ifdef _WIN32
QNetworkReply::NetworkError mapDirectHttpError(ChiakiErrorCode err, long httpCode) {
    if (err == CHIAKI_ERR_TIMEOUT)
        return QNetworkReply::TimeoutError;
    if (err != CHIAKI_ERR_SUCCESS)
        return QNetworkReply::UnknownNetworkError;
    if (httpCode == 400)
        return QNetworkReply::ProtocolInvalidOperationError;
    if (httpCode == 401)
        return QNetworkReply::AuthenticationRequiredError;
    if (httpCode == 403)
        return QNetworkReply::ContentAccessDenied;
    if (httpCode == 404)
        return QNetworkReply::ContentNotFoundError;
    if (httpCode >= 500)
        return QNetworkReply::InternalServerError;
    if (httpCode >= 400)
        return QNetworkReply::ProtocolInvalidOperationError;
    return QNetworkReply::NoError;
}
#endif
}

JsonRequester::JsonRequester(QObject* parent) : QObject(parent), networkManager(new QNetworkAccessManager(this)) {
    connect(networkManager, &QNetworkAccessManager::finished, this, &JsonRequester::onRequestFinished);
}

QString JsonRequester::generateBearerAuthHeader(QString bearerToken) {
    return QString("Bearer %1").arg(bearerToken);
}

QString JsonRequester::generateBasicAuthHeader(QString username, QString password) {
    QString combined = QString("%1:%2").arg(username).arg(password);
    QString authHeader = "Basic " + combined.toUtf8().toBase64();
    return authHeader;
}

void JsonRequester::makePostRequest(const QString& url, const QString& authHeader, const QString contentType,
                                    const QString body) {
    makeRequest(true, url, authHeader, contentType, body);
}

void JsonRequester::makeGetRequest(const QString& url, const QString& authHeader, const QString contentType) {
    makeRequest(false, url, authHeader, contentType, nullptr);
}

void JsonRequester::makeRequest(bool post, const QString& url, const QString& authHeader, const QString contentType,
                                const QString body) {
#ifdef _WIN32
    if (qEnvironmentVariable("PS5LINK_BYPASS_TUN") == QLatin1String("1")) {
        const QPointer<JsonRequester> guard(this);
        const QByteArray urlUtf8 = url.toUtf8();
        const QByteArray authUtf8 = authHeader.toUtf8();
        const QByteArray ctUtf8 = contentType.toUtf8();
        const QByteArray bodyUtf8 = post ? body.toUtf8() : QByteArray();
        QThread* worker = QThread::create([guard, post, url, urlUtf8, authUtf8, ctUtf8, bodyUtf8]() {
            long httpCode = 0;
            char* respData = nullptr;
            size_t respLen = 0;
            char errBuf[256] = {0};
            const ChiakiErrorCode rc = chiaki_http_direct_request(
                post,
                urlUtf8.constData(),
                authUtf8.isEmpty() ? nullptr : authUtf8.constData(),
                ctUtf8.isEmpty() ? nullptr : ctUtf8.constData(),
                post ? bodyUtf8.constData() : nullptr,
                kRequestTimeoutMs,
                &httpCode,
                &respData,
                &respLen,
                errBuf,
                sizeof(errBuf),
                nullptr);
            QByteArray payload;
            if (respData && respLen > 0)
                payload = QByteArray(respData, static_cast<qsizetype>(respLen));
            std::free(respData);

            const QNetworkReply::NetworkError netErr = mapDirectHttpError(rc, httpCode);
            const QString errStr = rc == CHIAKI_ERR_TIMEOUT
                ? QStringLiteral("Request timed out")
                : (rc != CHIAKI_ERR_SUCCESS
                    ? QString::fromUtf8(errBuf)
                    : QStringLiteral("HTTP %1").arg(httpCode));

            if (!guard)
                return;
            QMetaObject::invokeMethod(guard.data(), [guard, url, payload, netErr, errStr]() {
                if (!guard)
                    return;
                if (netErr == QNetworkReply::NoError) {
                    const QJsonDocument jsonDocument = QJsonDocument::fromJson(payload);
                    emit guard->requestFinished(url, jsonDocument);
                } else {
                    emit guard->requestError(url, errStr, netErr);
                }
            }, Qt::QueuedConnection);
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
        return;
    }
#endif
    QUrl q_url(url);
    QNetworkRequest request(q_url);
    request.setRawHeader("Authorization", authHeader.toUtf8());
    request.setRawHeader("Content-Type", contentType.toUtf8());

    QNetworkReply* reply;
    if (post) {
        QByteArray postData = body.toUtf8();
        reply = networkManager->post(request, postData);
    } else {
        reply = networkManager->get(request);
    }

    QTimer* timeoutTimer = new QTimer(reply);
    timeoutTimer->setSingleShot(true);
    connect(timeoutTimer, &QTimer::timeout, reply, [reply]() {
        if (!reply->isFinished()) {
            reply->setProperty("timed_out", true);
            reply->abort();
        }
    });
    timeoutTimer->start(kRequestTimeoutMs);

    currentReplies.insert(reply, url);
}

void JsonRequester::onRequestFinished(QNetworkReply* reply) {
    const QString url = currentReplies.value(reply);
    currentReplies.remove(reply);

    if (reply->error() == QNetworkReply::NoError) {
        const QByteArray data = reply->readAll();
        const QJsonDocument jsonDocument = QJsonDocument::fromJson(data);

        emit requestFinished(url, jsonDocument);
    } else {
        const bool timedOut = reply->property("timed_out").toBool();
        const QString errorString = timedOut ? QStringLiteral("Request timed out") : reply->errorString();
        emit requestError(url, errorString, reply->error());
    }

    reply->deleteLater();
}
