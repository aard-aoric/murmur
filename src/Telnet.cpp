#include "Telnet.h"

using namespace TelnetCode;

Telnet::Telnet(QObject *parent) : QObject(parent)
{
    connect(&m_socket, &QTcpSocket::connected, this, &Telnet::connected);
    connect(&m_socket, &QTcpSocket::disconnected, this, &Telnet::disconnected);
    connect(&m_socket, &QTcpSocket::readyRead, this, &Telnet::onReadyRead);
    connect(&m_socket, &QTcpSocket::errorOccurred, this, [this] { emit failed(m_socket.errorString()); });
    connect(&m_socket, &QTcpSocket::hostFound, this, [this] {
        emit progress("Host found: " + m_socket.peerName() + ", connecting...");
    });
    m_connectTimer.setSingleShot(true);
    connect(&m_connectTimer, &QTimer::timeout, this, [this] {
        if (m_socket.state() != QAbstractSocket::ConnectedState) {
            m_socket.abort();
            emit failed("connect timed out after 15 s");
        }
    });
}

void Telnet::connectTo(const QString &host, quint16 port)
{
    endCompression();
    m_state = State::Data;
    m_text.clear();
    m_sbData.clear();
    emit progress(QString("Connecting to %1:%2 ...").arg(host).arg(port));
    m_socket.abort();
    m_socket.connectToHost(host, port);
    m_connectTimer.start(15000);
}

void Telnet::disconnectFromHost() { m_socket.disconnectFromHost(); }

void Telnet::endCompression()
{
    if (m_compressed) inflateEnd(&m_zs);
    m_compressed = false;
}

// MCCP v2: after IAC SB COMPRESS2 IAC SE every byte from the server is one zlib stream,
// until that stream ends (then plain bytes again).
void Telnet::inflateAndProcess(const QByteArray &compressed)
{
    m_zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(compressed.constData()));
    m_zs.avail_in = uInt(compressed.size());
    QByteArray out;
    char buf[16384];
    int rc;
    do {   // a full output buffer means more may be waiting inside zlib
        m_zs.next_out = reinterpret_cast<Bytef *>(buf);
        m_zs.avail_out = sizeof buf;
        rc = inflate(&m_zs, Z_SYNC_FLUSH);
        out.append(buf, int(sizeof buf - m_zs.avail_out));
    } while (rc == Z_OK && m_zs.avail_out == 0);
    const QByteArray rest = rc == Z_STREAM_END
        ? QByteArray(reinterpret_cast<const char *>(m_zs.next_in), int(m_zs.avail_in)) : QByteArray();
    if (rc != Z_OK && rc != Z_STREAM_END && rc != Z_BUF_ERROR) {   // BUF_ERROR = no input left
        endCompression();
        emit failed(QString("compressed data is corrupt (zlib %1)").arg(rc));
        m_socket.abort();
        return;
    }
    if (rc == Z_STREAM_END) endCompression();
    process(out);
    if (!rest.isEmpty()) process(rest);
}

bool Telnet::isConnected() const { return m_socket.state() == QAbstractSocket::ConnectedState; }

void Telnet::sendRaw(const QByteArray &bytes)
{
    if (isConnected())
        m_socket.write(bytes);
}

void Telnet::sendLine(const QByteArray &text)
{
    QByteArray out = text;
    out.replace("\xff", "\xff\xff");
    sendRaw(out + "\r\n");
}

void Telnet::sendNegotiation(unsigned char verb, unsigned char option)
{
    const char seq[3] = {char(IAC), char(verb), char(option)};
    sendRaw(QByteArray(seq, 3));
}

void Telnet::flushText()
{
    if (!m_text.isEmpty()) {
        emit text(m_text);
        m_text.clear();
    }
}

// Events are emitted in stream order: text before a GMCP message stays before it.
void Telnet::onReadyRead()
{
    const QByteArray raw = m_socket.readAll();
    if (m_compressed) inflateAndProcess(raw);
    else process(raw);
}

void Telnet::process(const QByteArray &data)
{
    emit packet(data);
    for (int i = 0; i < data.size(); ++i) {
        const unsigned char b = data[i];
        switch (m_state) {
        case State::Data:
            if (b == IAC) m_state = State::Iac;
            else if (b != '\r') m_text.append(char(b));
            break;
        case State::Iac:
            m_state = State::Data;
            if (b == IAC) m_text.append(char(IAC));
            else if (b >= WILL && b <= DONT) { m_verb = b; m_state = State::Option; }
            else if (b == SB) m_state = State::SbOption;
            else if (b == GA || b == EOR) { flushText(); emit goAhead(); }
            break;
        case State::Option:
            flushText();
            emit negotiation(m_verb, b);
            m_state = State::Data;
            break;
        case State::SbOption:
            m_sbOption = b;
            m_sbData.clear();
            m_state = State::SbData;
            break;
        case State::SbData:
            if (b == IAC) m_state = State::SbIac;
            else m_sbData.append(char(b));
            break;
        case State::SbIac:
            if (b == SE) {
                flushText();
                emit subnegotiation(m_sbOption, m_sbData);
                m_state = State::Data;
                if (m_sbOption == MCCP2) {          // the rest is compressed
                    m_compressed = inflateInit(&m_zs) == Z_OK;
                    const QByteArray rest = data.mid(i + 1);
                    if (m_compressed && !rest.isEmpty()) inflateAndProcess(rest);
                    return;
                }
            } else {
                if (b == IAC) m_sbData.append(char(IAC));
                m_state = State::SbData;
            }
            break;
        }
    }
    flushText();
}
