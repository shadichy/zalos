#include "business_tools.h"

#include "platform/ui_prefs.h"
#include "zalo_client_internal.h"

#include <QPointer>
#include <QSet>

#include <utility>

namespace Zalos::Core::Network {

using namespace Detail;

BusinessTools::BusinessTools(Hooks hooks, Platform::UiState* ui, QObject* parent)
    : QObject(parent), m_hooks(std::move(hooks)), m_ui(ui) {}

ZaloSession* BusinessTools::session() const { return m_hooks.session ? m_hooks.session() : nullptr; }

QString BusinessTools::myUid() const { return m_hooks.myUid ? m_hooks.myUid() : QString(); }

QString BusinessTools::language() const { return m_hooks.language ? m_hooks.language() : QString(); }

QString BusinessTools::tr(const QString& vi, const QString& en) const { return m_hooks.tr ? m_hooks.tr(vi, en) : en; }

void BusinessTools::notice(const QString& text) const {
    if (m_hooks.notice) m_hooks.notice(text);
}

void BusinessTools::setPackage(bool has, const QString& name) {
    if (m_hasPackage == has && m_packageName == name) return;
    m_hasPackage = has;
    m_packageName = name;
    emit packageChanged();
}

void BusinessTools::loadForTab(const QString& tab) {
    if (tab == QLatin1String("catalog")) loadCatalogs();
    else if (tab == QLatin1String("autoreply")) loadAutoReplies();
    else loadProfile();
}

void BusinessTools::showTab(const QString& tab) {
    m_tab = tab;
    emit tabChanged();
    m_ui->setShowBusinessToolsModal(true);
    loadForTab(tab);
}

void BusinessTools::open() { showTab(QStringLiteral("profile")); }

void BusinessTools::openCatalog() { showTab(QStringLiteral("catalog")); }

void BusinessTools::openAutoReply() { showTab(QStringLiteral("autoreply")); }

void BusinessTools::openPackage() { showTab(QStringLiteral("package")); }

void BusinessTools::setTab(const QString& tab) {
    if (tab == m_tab) return;
    m_tab = tab;
    emit tabChanged();
    if (m_ui->showBusinessToolsModal()) loadForTab(m_tab);
}

void BusinessTools::reset() {
    m_loading = false;
    m_profile.clear();
    m_catalogs.clear();
    m_selectedCatalogId.clear();
    m_products.clear();
    m_autoReplies.clear();
    m_hasPackage = false;
    m_packageName.clear();
}

void BusinessTools::loadProfile() {
    if (!session() || myUid().isEmpty()) return;
    m_loading = true;
    emit dataChanged();
    QPointer<BusinessTools> self(this);
    session()->fetchBizAccount(myUid(), [self](bool ok, const QJsonValue& data, const QString& err, int code) {
        if (!self) return;
        self->m_loading = false;
        if (!ok) {
            if (code != 0) self->notice(self->m_hooks.friendlyError(err, code));
            emit self->dataChanged();
            return;
        }
        const QJsonObject obj = data.toObject();
        const QJsonObject biz = obj.value(QLatin1String("biz")).toObject();
        const QJsonObject startPage = obj.value(QLatin1String("setting_start_page")).toObject();
        const int pkgId = obj.value(QLatin1String("pkgId")).toVariant().toInt();
        self->m_profile = QVariantMap{
            {"pkgId", pkgId},
            {"cate", biz.value(QLatin1String("cate")).toVariant().toInt()},
            {"addr", biz.value(QLatin1String("addr")).toString()},
            {"website", biz.value(QLatin1String("website")).toString()},
            {"email", biz.value(QLatin1String("email")).toString()},
            {"desc", biz.value(QLatin1String("desc")).toString()},
            {"ctaCatalog", startPage.value(QLatin1String("cta_catalog")).toString()}
        };
        if (pkgId > 0 && !self->m_hasPackage) {
            self->m_hasPackage = true;
            emit self->packageChanged();
        }
        emit self->dataChanged();
    });
}

void BusinessTools::loadCatalogs() {
    if (!session()) return;
    m_loading = true;
    emit dataChanged();
    fetchCatalogPage(0, {}, ++m_catalogLoadGen);
}

void BusinessTools::fetchCatalogPage(int page, QVariantList collected, quint64 gen) {
    if (!session()) return;
    QPointer<BusinessTools> self(this);
    session()->fetchCatalogList(page, kCatalogPageLimit,
        [self, page, collected, gen](bool ok, const QJsonValue& data, const QString& err, int code) mutable {
        if (!self || gen != self->m_catalogLoadGen) return;
        if (!ok) {
            if (page > 0 && !collected.isEmpty()) {
                self->applyCatalogs(collected);
                return;
            }
            self->m_loading = false;
            self->notice(self->m_hooks.friendlyError(err, code));
            emit self->dataChanged();
            return;
        }
        const QJsonObject obj = data.toObject();
        QSet<QString> seen;
        for (const QVariant& c : std::as_const(collected)) seen.insert(c.toMap().value(QStringLiteral("id")).toString());
        const QJsonArray items = obj.value(QLatin1String("items")).toArray();
        for (const QJsonValue& v : items) {
            const QJsonObject c = v.toObject();
            const QString id = idOf(c.value(QLatin1String("id")));
            if (id.isEmpty() || seen.contains(id)) continue;
            seen.insert(id);
            collected.append(QVariantMap{
                {"id", id},
                {"name", c.value(QLatin1String("name")).toString()},
                {"isDefault", c.value(QLatin1String("isDefault")).toBool()},
                {"totalProduct", c.value(QLatin1String("totalProduct")).toVariant().toInt()},
                {"path", c.value(QLatin1String("path")).toString()}
            });
        }
        const bool hasMore = obj.value(QLatin1String("has_more")).toVariant().toInt() != 0;
        if (hasMore && !items.isEmpty() && page + 1 < kMaxCatalogPages) {
            self->fetchCatalogPage(page + 1, std::move(collected), gen);
            return;
        }
        self->applyCatalogs(collected);
    });
}

void BusinessTools::applyCatalogs(const QVariantList& cats) {
    m_catalogs = cats;
    QString nextSelected = m_selectedCatalogId;
    bool selectedFound = false;
    for (const QVariant& c : cats) {
        if (c.toMap().value(QStringLiteral("id")).toString() == nextSelected) {
            selectedFound = true;
            break;
        }
    }
    if (!selectedFound) nextSelected = cats.isEmpty() ? QString() : cats.first().toMap().value(QStringLiteral("id")).toString();
    m_selectedCatalogId = nextSelected;
    if (nextSelected.isEmpty()) {
        m_products.clear();
        m_loading = false;
        emit dataChanged();
        return;
    }
    selectCatalog(nextSelected);
}

void BusinessTools::selectCatalog(const QString& catalogId) {
    m_selectedCatalogId = catalogId;
    if (catalogId.isEmpty() || !session()) {
        m_products.clear();
        m_loading = false;
        emit dataChanged();
        return;
    }
    m_loading = true;
    emit dataChanged();
    QPointer<BusinessTools> self(this);
    session()->fetchProductCatalogList(catalogId, 0, 100, [self, catalogId](bool ok, const QJsonValue& data, const QString& err, int code) {
        if (!self || self->m_selectedCatalogId != catalogId) return;
        self->m_loading = false;
        if (!ok) {
            self->notice(self->m_hooks.friendlyError(err, code));
            emit self->dataChanged();
            return;
        }
        QVariantList prods;
        const QJsonArray items = data.toObject().value(QLatin1String("items")).toArray();
        for (const QJsonValue& v : items) {
            const QJsonObject p = v.toObject();
            const QString pid = idOf(p.value(QLatin1String("product_id")));
            if (pid.isEmpty()) continue;
            QStringList photos;
            for (const QJsonValue& ph : p.value(QLatin1String("product_photos")).toArray()) {
                const QString u = ph.toString();
                if (!u.isEmpty()) photos.append(u);
            }
            const QString currency = p.value(QLatin1String("currency_unit")).toString(QStringLiteral("₫"));
            const QString price = p.value(QLatin1String("price")).toVariant().toString();
            prods.append(QVariantMap{
                {"productId", pid},
                {"catalogId", idOf(p.value(QLatin1String("catalog_id")))},
                {"name", p.value(QLatin1String("product_name")).toString()},
                {"price", price},
                {"currency", currency},
                {"description", p.value(QLatin1String("description")).toString()},
                {"path", p.value(QLatin1String("path")).toString()},
                {"photos", photos},
                {"image", photos.isEmpty() ? QString() : photos.first()},
                {"createTime", p.value(QLatin1String("create_time")).toVariant().toLongLong()}
            });
        }
        self->m_products = prods;
        emit self->dataChanged();
    });
}

void BusinessTools::createCatalog(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || !session()) return;
    QPointer<BusinessTools> self(this);
    session()->createCatalog(trimmed, [self](bool ok, const QJsonValue& data, const QString& err, int code) {
        if (!self) return;
        if (!ok) {
            self->notice(self->m_hooks.friendlyError(err, code));
            return;
        }
        const QString createdId = idOf(data.toObject().value(QLatin1String("item")).toObject().value(QLatin1String("id")));
        if (!createdId.isEmpty()) self->m_selectedCatalogId = createdId;
        self->notice(self->tr("Đã tạo danh mục sản phẩm", "Catalog created"));
        self->loadCatalogs();
    });
}

void BusinessTools::updateCatalog(const QString& catalogId, const QString& name) {
    const QString trimmed = name.trimmed();
    if (catalogId.isEmpty() || trimmed.isEmpty() || !session()) return;
    QPointer<BusinessTools> self(this);
    session()->updateCatalog(catalogId, trimmed, [self](bool ok, const QJsonValue&, const QString& err, int code) {
        if (!self) return;
        if (!ok) {
            self->notice(self->m_hooks.friendlyError(err, code));
            return;
        }
        self->notice(self->tr("Đã cập nhật danh mục", "Catalog updated"));
        self->loadCatalogs();
    });
}

void BusinessTools::deleteCatalog(const QString& catalogId) {
    if (catalogId.isEmpty() || !session()) return;
    QPointer<BusinessTools> self(this);
    session()->deleteCatalog(catalogId, [self, catalogId](bool ok, const QJsonValue&, const QString& err, int code) {
        if (!self) return;
        if (!ok) {
            self->notice(self->m_hooks.friendlyError(err, code));
            return;
        }
        if (self->m_selectedCatalogId == catalogId) self->m_selectedCatalogId.clear();
        self->notice(self->tr("Đã xóa danh mục", "Catalog deleted"));
        self->loadCatalogs();
    });
}

void BusinessTools::createProduct(const QString& catalogId, const QString& name,
                                         const QString& price, const QString& description) {
    const QString cid = catalogId.isEmpty() ? m_selectedCatalogId : catalogId;
    if (cid.isEmpty() || name.trimmed().isEmpty() || !session()) return;
    QPointer<BusinessTools> self(this);
    session()->createProductCatalog(
        cid, name.trimmed(), price.trimmed(), description.trimmed(), {},
        [self, cid](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!self) return;
            if (!ok) {
                self->notice(self->m_hooks.friendlyError(err, code));
                return;
            }
            self->notice(self->tr("Đã thêm sản phẩm vào danh mục", "Product added to catalog"));
            self->selectCatalog(cid);
        });
}

void BusinessTools::updateProduct(const QString& catalogId, const QString& productId,
                                         const QString& name, const QString& price,
                                         const QString& description, qint64 createTime) {
    const QString cid = catalogId.isEmpty() ? m_selectedCatalogId : catalogId;
    if (cid.isEmpty() || productId.isEmpty() || name.trimmed().isEmpty()
        || !session()) return;
    QStringList photos;
    for (const QVariant& item : std::as_const(m_products)) {
        const QVariantMap m = item.toMap();
        if (m.value(QLatin1String("productId")).toString() == productId) {
            photos = m.value(QLatin1String("photos")).toStringList();
            break;
        }
    }
    QPointer<BusinessTools> self(this);
    session()->updateProductCatalog(
        cid, productId, name.trimmed(), price.trimmed(), description.trimmed(), photos, createTime,
        [self, cid](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!self) return;
            if (!ok) {
                self->notice(self->m_hooks.friendlyError(err, code));
                return;
            }
            self->notice(self->tr("Đã cập nhật sản phẩm", "Product updated"));
            self->selectCatalog(cid);
        });
}

void BusinessTools::deleteProduct(const QString& catalogId, const QString& productId) {
    const QString cid = catalogId.isEmpty() ? m_selectedCatalogId : catalogId;
    if (cid.isEmpty() || productId.isEmpty() || !session()) return;
    QPointer<BusinessTools> self(this);
    session()->deleteProductCatalog(
        cid, {productId},
        [self, cid](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!self) return;
            if (!ok) {
                self->notice(self->m_hooks.friendlyError(err, code));
                return;
            }
            self->notice(self->tr("Đã xóa sản phẩm", "Product deleted"));
            self->selectCatalog(cid);
        });
}

void BusinessTools::loadAutoReplies() {
    if (!session()) return;
    m_loading = true;
    emit dataChanged();
    QPointer<BusinessTools> self(this);
    session()->fetchAutoReplyList(language(), [self](bool ok, const QJsonValue& data, const QString& err, int code) {
        if (!self) return;
        self->m_loading = false;
        if (!ok) {
            self->notice(self->m_hooks.friendlyError(err, code));
            emit self->dataChanged();
            return;
        }
        QVariantList rules;
        const QJsonArray items = data.toObject().value(QLatin1String("item")).toArray();
        for (const QJsonValue& v : items) {
            const QJsonObject r = v.toObject();
            rules.append(QVariantMap{
                {"id", r.value(QLatin1String("id")).toVariant().toLongLong()},
                {"content", r.value(QLatin1String("content")).toString()},
                {"enable", r.value(QLatin1String("enable")).toBool()},
                {"scope", r.value(QLatin1String("scope")).toInt()},
                {"startTime", r.value(QLatin1String("startTime")).toVariant().toLongLong()},
                {"endTime", r.value(QLatin1String("endTime")).toVariant().toLongLong()},
                {"uids", r.value(QLatin1String("uids")).toVariant().toStringList()}
            });
        }
        self->m_autoReplies = rules;
        emit self->dataChanged();
    });
}

void BusinessTools::createAutoReply(const QString& content, bool enable, int scope,
                                           qint64 startTime, qint64 endTime) {
    const QString trimmed = content.trimmed();
    if (trimmed.isEmpty() || !session()) return;
    QPointer<BusinessTools> self(this);
    session()->createAutoReply(
        language(), trimmed, enable, startTime, endTime, scope, {},
        [self](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!self) return;
            if (!ok) {
                self->notice(self->m_hooks.friendlyError(err, code));
                return;
            }
            self->notice(self->tr("Đã tạo cấu hình trả lời tự động", "Auto reply created"));
            self->loadAutoReplies();
        });
}

void BusinessTools::updateAutoReply(qint64 id, const QString& content, bool enable, int scope,
                                           qint64 startTime, qint64 endTime) {
    const QString trimmed = content.trimmed();
    if (id <= 0 || trimmed.isEmpty() || !session()) return;
    QStringList uids;
    for (const QVariant& v : std::as_const(m_autoReplies)) {
        const QVariantMap m = v.toMap();
        if (m.value(QLatin1String("id")).toLongLong() == id) {
            uids = m.value(QLatin1String("uids")).toStringList();
            break;
        }
    }
    QPointer<BusinessTools> self(this);
    session()->updateAutoReply(
        language(), id, trimmed, enable, startTime, endTime, scope, uids,
        [self](bool ok, const QJsonValue&, const QString& err, int code) {
            if (!self) return;
            if (!ok) {
                self->notice(self->m_hooks.friendlyError(err, code));
                return;
            }
            self->notice(self->tr("Đã cập nhật cấu hình trả lời tự động", "Auto reply updated"));
            self->loadAutoReplies();
        });
}

void BusinessTools::deleteAutoReply(qint64 id) {
    if (id <= 0 || !session()) return;
    QPointer<BusinessTools> self(this);
    session()->deleteAutoReply(language(), id, [self](bool ok, const QJsonValue&, const QString& err, int code) {
        if (!self) return;
        if (!ok) {
            self->notice(self->m_hooks.friendlyError(err, code));
            return;
        }
        self->notice(self->tr("Đã xóa cấu hình trả lời tự động", "Auto reply deleted"));
        self->loadAutoReplies();
    });
}

}
