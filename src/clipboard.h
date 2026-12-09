#pragma once

class QWidget;
namespace pv {
class Secret;
void copySecret(const Secret &secret, QWidget *owner);
}

