#include "Stats/Stats.h"
int main()
{
    int Effects = 0;
    DS_PROFILE_SCOPE(Matrix);
    DS_STAT_INC(DrawCalls);
    DS_STAT_ADD(UploadBytes, ++Effects);
    DS_STAT_SET(IndexCount, ++Effects);
    return Effects;
}
