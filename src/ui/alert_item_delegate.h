#ifndef ZoneGuardAI_UI_ALERT_ITEM_DELEGATE_H_
#define ZoneGuardAI_UI_ALERT_ITEM_DELEGATE_H_

#include <QStyledItemDelegate>

namespace ZoneGuardAI
{
namespace UI
{
/** Paints an alert as a card: warning sign, what happened, where and when. */
class AlertItemDelegate : public QStyledItemDelegate
{
    Q_OBJECT

 public:
    /** Second line of the card; the first is the display role. */
    static constexpr int kDetailRole{Qt::UserRole + 1};

    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter,
               QStyleOptionViewItem const& option,
               QModelIndex const& index) const override;
    QSize sizeHint(QStyleOptionViewItem const& option, QModelIndex const& index) const override;
};

}  // namespace UI
}  // namespace ZoneGuardAI
#endif  // ZoneGuardAI_UI_ALERT_ITEM_DELEGATE_H_
