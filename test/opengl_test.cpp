#include <TestGKSOpen.h>
#include <gks/gks.h>
#include <gks/gkserror.h>

#if defined(GKS_TEST_OPENGL) != defined(GKS_OPENGL)
#error GKS_OPENGL must match the OpenGL manifest feature
#endif

TEST_F(TestGKSOpen, openGlRegistryFollowsTheManifestFeature)
{
    Gwscat category{};

    const Gint status = ginqwscategory(GWSTYPE_OPENGL, &category);

#ifdef GKS_OPENGL
    EXPECT_EQ(GERROR_NONE, status);
#else
    EXPECT_NE(GERROR_NONE, status);
#endif
}
