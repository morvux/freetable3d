#include "DialogueDimensions.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSettings>
#include <QVBoxLayout>

DialogueDimensions::DialogueDimensions(const QString& titre,
                                       const QStringList& dimensions,
                                       const QVector<double>& valeursInitiales,
                                       QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(titre);

    auto* formulaire = new QFormLayout;

    auto ajouterChamp = [&](const QString& nom, double valeur, double minimum) {
        auto* champ = new QDoubleSpinBox;
        champ->setDecimals(2);
        champ->setRange(minimum, 100000.0);
        champ->setValue(valeur);
        formulaire->addRow(nom, champ);
        m_champs.append(champ);
    };

    for (int i = 0; i < dimensions.size(); ++i)
        ajouterChamp(dimensions[i], valeursInitiales.value(i, 10.0), 0.01);

    ajouterChamp(tr("Position X (mm)"), 0.0, -100000.0);
    ajouterChamp(tr("Position Y (mm)"), 0.0, -100000.0);
    ajouterChamp(tr("Position Z (mm)"), 0.0, -100000.0);

    // Par défaut, la pièce créée est centrée sur le plateau (posée dessus) ; la position saisie ne
    // sert que si la case est décochée. Le choix est mémorisé.
    m_centrer = new QCheckBox(tr("Centrer sur le plateau"));
    m_centrer->setChecked(QSettings("FreeTable3D", "FreeTable3D").value("creation/centrer", true).toBool());
    formulaire->addRow(m_centrer);
    const int premierePosition = m_champs.size() - 3;
    auto majPosition = [this, premierePosition](bool centre) {
        for (int i = premierePosition; i < m_champs.size(); ++i)
            m_champs[i]->setEnabled(!centre);
    };
    majPosition(m_centrer->isChecked());
    connect(m_centrer, &QCheckBox::toggled, this, [this, majPosition](bool centre) {
        majPosition(centre);
        QSettings("FreeTable3D", "FreeTable3D").setValue("creation/centrer", centre);
    });

    auto* boutons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(boutons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(boutons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* principal = new QVBoxLayout(this);
    principal->addLayout(formulaire);
    principal->addWidget(boutons);
}

QVector<double> DialogueDimensions::valeurs() const
{
    QVector<double> resultat;
    for (const QDoubleSpinBox* champ : m_champs)
        resultat.append(champ->value());
    return resultat;
}

bool DialogueDimensions::centrer() const
{
    return m_centrer && m_centrer->isChecked();
}
