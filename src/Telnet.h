// Telnet connection: strips IAC sequences out of the byte stream and reports them.
#pragma once
#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <zlib.h>

namespace TelnetCode {
enum : unsigned char {
    IAC = 255, DONT = 254, DO = 253, WONT = 252, WILL = 251,
    SB = 250, GA = 249, SE = 240, EOR = 239,
    ECHO = 1, SGA = 3, TTYPE = 24, NAWS = 31, MCCP2 = 86, AARDWOLF = 102, GMCP = 201,
};
}

class Telnet : public QObject {
    Q_OBJECT
public:
    explicit Telnet(QObject *parent = nullptr);
    void connectTo(const QString &host, quint16 port);
    void disconnectFromHost();
    bool isConnected() const;
    bool isIdle() const { return m_socket.state() == QAbstractSocket::UnconnectedState; }
    void sendRaw(const QByteArray &bytes);          // as is (SendPkt)
    void sendLine(const QByteArray &text);          // IAC doubled, CR LF added
    void sendNegotiation(unsigned char verb, unsigned char option);

signals:
    void connected();
    void disconnected();
    void packet(const QByteArray &raw);             // every chunk as received
    void text(const QByteArray &bytes);             // plain data, IAC removed
    void negotiation(unsigned char verb, unsigned char option);
    void subnegotiation(unsigned char option, const QByteArray &data);
    void goAhead();
    void progress(const QString &message);          // connecting...
    void failed(const QString &reason);             // connect or socket error

private:
    void onReadyRead();
    void process(const QByteArray &data);   // telnet parsing of plain (decompressed) bytes
    void inflateAndProcess(const QByteArray &compressed);
    void endCompression();
    void flushText();

    enum class State { Data, Iac, Option, SbOption, SbData, SbIac };
    QTcpSocket m_socket;
    QTimer m_connectTimer;
    State m_state = State::Data;
    unsigned char m_verb = 0;
    unsigned char m_sbOption = 0;
    QByteArray m_text;
    QByteArray m_sbData;
    bool m_compressed = false;             // MCCP v2 stream active
    z_stream m_zs{};
};
