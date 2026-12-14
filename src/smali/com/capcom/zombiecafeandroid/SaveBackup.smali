.class public Lcom/capcom/zombiecafeandroid/SaveBackup;
.super Ljava/lang/Object;

# interfaces
.implements Ljava/lang/Runnable;
.implements Landroid/content/DialogInterface$OnClickListener;


# instance fields
.field private activity:Landroid/app/Activity;

.field private mode:I


# direct methods
.method public constructor <init>(Landroid/app/Activity;I)V
    .locals 0

    invoke-direct {p0}, Ljava/lang/Object;-><init>()V

    iput-object p1, p0, Lcom/capcom/zombiecafeandroid/SaveBackup;->activity:Landroid/app/Activity;

    iput p2, p0, Lcom/capcom/zombiecafeandroid/SaveBackup;->mode:I

    return-void
.end method

.method public static native nativeExportSave(ILjava/lang/String;Ljava/lang/String;)Z
.end method

.method public static native nativeImportSave(ILjava/lang/String;Ljava/lang/String;)Z
.end method

.method public static openMenu()V
    .locals 3

    invoke-static {}, Lcom/capcom/zombiecafeandroid/ZombieCafeAndroid;->getContext()Landroid/content/Context;

    move-result-object v0

    instance-of v1, v0, Landroid/app/Activity;

    if-eqz v1, :cond_ret

    check-cast v0, Landroid/app/Activity;

    new-instance v1, Lcom/capcom/zombiecafeandroid/SaveBackup;

    const/4 v2, 0x0

    invoke-direct {v1, v0, v2}, Lcom/capcom/zombiecafeandroid/SaveBackup;-><init>(Landroid/app/Activity;I)V

    invoke-virtual {v0, v1}, Landroid/app/Activity;->runOnUiThread(Ljava/lang/Runnable;)V

    :cond_ret
    return-void
.end method

.method private static toast(Landroid/content/Context;Ljava/lang/String;)V
    .locals 1

    const/4 v0, 0x1

    invoke-static {p0, p1, v0}, Landroid/widget/Toast;->makeText(Landroid/content/Context;Ljava/lang/CharSequence;I)Landroid/widget/Toast;

    move-result-object v0

    invoke-virtual {v0}, Landroid/widget/Toast;->show()V

    return-void
.end method

.method public static handleActivityResult(Landroid/app/Activity;IILandroid/content/Intent;)Z
    .locals 7

    const/16 v0, 0x7a01

    if-eq p1, v0, :cond_ours

    const/16 v0, 0x7a02

    if-eq p1, v0, :cond_ours

    const/4 v0, 0x0

    return v0

    :cond_ours
    const/4 v0, -0x1

    if-ne p2, v0, :cond_handled

    if-eqz p3, :cond_handled

    invoke-virtual {p3}, Landroid/content/Intent;->getData()Landroid/net/Uri;

    move-result-object v0

    if-eqz v0, :cond_handled

    invoke-virtual {p0}, Landroid/app/Activity;->getFilesDir()Ljava/io/File;

    move-result-object v2

    invoke-virtual {v2}, Ljava/io/File;->getAbsolutePath()Ljava/lang/String;

    move-result-object v2

    invoke-virtual {p0}, Landroid/app/Activity;->getApplicationInfo()Landroid/content/pm/ApplicationInfo;

    move-result-object v3

    iget-object v3, v3, Landroid/content/pm/ApplicationInfo;->dataDir:Ljava/lang/String;

    invoke-virtual {p0}, Landroid/app/Activity;->getContentResolver()Landroid/content/ContentResolver;

    move-result-object v4

    :try_start_0
    const/16 v1, 0x7a01

    if-ne p1, v1, :cond_do_import

    const-string v1, "w"

    invoke-virtual {v4, v0, v1}, Landroid/content/ContentResolver;->openFileDescriptor(Landroid/net/Uri;Ljava/lang/String;)Landroid/os/ParcelFileDescriptor;

    move-result-object v1

    if-eqz v1, :cond_fail_exp

    invoke-virtual {v1}, Landroid/os/ParcelFileDescriptor;->detachFd()I

    move-result v5

    invoke-static {v5, v2, v3}, Lcom/capcom/zombiecafeandroid/SaveBackup;->nativeExportSave(ILjava/lang/String;Ljava/lang/String;)Z

    move-result v6

    if-eqz v6, :cond_fail_exp

    const-string v1, "Save exported!"

    invoke-static {p0, v1}, Lcom/capcom/zombiecafeandroid/SaveBackup;->toast(Landroid/content/Context;Ljava/lang/String;)V

    goto :cond_handled

    :cond_fail_exp
    const-string v1, "Failed to export save"

    invoke-static {p0, v1}, Lcom/capcom/zombiecafeandroid/SaveBackup;->toast(Landroid/content/Context;Ljava/lang/String;)V

    goto :cond_handled

    :cond_do_import
    const-string v1, "r"

    invoke-virtual {v4, v0, v1}, Landroid/content/ContentResolver;->openFileDescriptor(Landroid/net/Uri;Ljava/lang/String;)Landroid/os/ParcelFileDescriptor;

    move-result-object v1

    if-eqz v1, :cond_fail_imp

    invoke-virtual {v1}, Landroid/os/ParcelFileDescriptor;->detachFd()I

    move-result v5

    invoke-static {v5, v2, v3}, Lcom/capcom/zombiecafeandroid/SaveBackup;->nativeImportSave(ILjava/lang/String;Ljava/lang/String;)Z

    move-result v6

    if-eqz v6, :cond_fail_imp

    const-string v1, "Save imported! Restarting..."

    invoke-static {p0, v1}, Lcom/capcom/zombiecafeandroid/SaveBackup;->toast(Landroid/content/Context;Ljava/lang/String;)V

    invoke-virtual {p0}, Landroid/app/Activity;->getPackageManager()Landroid/content/pm/PackageManager;

    move-result-object v1

    invoke-virtual {p0}, Landroid/app/Activity;->getPackageName()Ljava/lang/String;

    move-result-object v2

    invoke-virtual {v1, v2}, Landroid/content/pm/PackageManager;->getLaunchIntentForPackage(Ljava/lang/String;)Landroid/content/Intent;

    move-result-object v1

    if-eqz v1, :cond_kill

    const v2, 0x14008000

    invoke-virtual {v1, v2}, Landroid/content/Intent;->addFlags(I)Landroid/content/Intent;

    invoke-virtual {p0, v1}, Landroid/app/Activity;->startActivity(Landroid/content/Intent;)V

    :cond_kill
    invoke-static {}, Landroid/os/Process;->myPid()I

    move-result v0

    invoke-static {v0}, Landroid/os/Process;->killProcess(I)V

    goto :cond_handled

    :cond_fail_imp
    const-string v1, "Invalid save backup file"

    invoke-static {p0, v1}, Lcom/capcom/zombiecafeandroid/SaveBackup;->toast(Landroid/content/Context;Ljava/lang/String;)V
    :try_end_0
    .catch Ljava/lang/Exception; {:try_start_0 .. :try_end_0} :catch_0

    goto :cond_handled

    :catch_0
    const-string v1, "Save operation failed"

    invoke-static {p0, v1}, Lcom/capcom/zombiecafeandroid/SaveBackup;->toast(Landroid/content/Context;Ljava/lang/String;)V

    :cond_handled
    const/4 v0, 0x1

    return v0
.end method


# virtual methods
.method public onClick(Landroid/content/DialogInterface;I)V
    .locals 5

    iget v0, p0, Lcom/capcom/zombiecafeandroid/SaveBackup;->mode:I

    iget-object v1, p0, Lcom/capcom/zombiecafeandroid/SaveBackup;->activity:Landroid/app/Activity;

    if-eqz v1, :cond_done

    const/4 v2, 0x1

    if-ne v0, v2, :cond_check_confirm

    new-instance v2, Landroid/content/Intent;

    const-string v3, "android.intent.action.CREATE_DOCUMENT"

    invoke-direct {v2, v3}, Landroid/content/Intent;-><init>(Ljava/lang/String;)V

    const-string v3, "android.intent.category.OPENABLE"

    invoke-virtual {v2, v3}, Landroid/content/Intent;->addCategory(Ljava/lang/String;)Landroid/content/Intent;

    const-string v3, "application/zip"

    invoke-virtual {v2, v3}, Landroid/content/Intent;->setType(Ljava/lang/String;)Landroid/content/Intent;

    const-string v3, "android.intent.extra.TITLE"

    const-string v4, "ZombieCafe_Save.zip"

    invoke-virtual {v2, v3, v4}, Landroid/content/Intent;->putExtra(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;

    const/16 v3, 0x7a01

    :try_start_exp
    invoke-virtual {v1, v2, v3}, Landroid/app/Activity;->startActivityForResult(Landroid/content/Intent;I)V
    :try_end_exp
    .catch Ljava/lang/Exception; {:try_start_exp .. :try_end_exp} :catch_exp

    goto :cond_done

    :catch_exp
    const-string v2, "File picker unavailable"

    invoke-static {v1, v2}, Lcom/capcom/zombiecafeandroid/SaveBackup;->toast(Landroid/content/Context;Ljava/lang/String;)V

    goto :cond_done

    :cond_check_confirm
    const/4 v2, 0x2

    if-ne v0, v2, :cond_check_import

    new-instance v2, Landroid/app/AlertDialog$Builder;

    invoke-direct {v2, v1}, Landroid/app/AlertDialog$Builder;-><init>(Landroid/content/Context;)V

    const-string v3, "Import Save?"

    invoke-virtual {v2, v3}, Landroid/app/AlertDialog$Builder;->setTitle(Ljava/lang/CharSequence;)Landroid/app/AlertDialog$Builder;

    const-string v3, "Importing replaces your current cafe save and restarts the game. Continue?"

    invoke-virtual {v2, v3}, Landroid/app/AlertDialog$Builder;->setMessage(Ljava/lang/CharSequence;)Landroid/app/AlertDialog$Builder;

    new-instance v3, Lcom/capcom/zombiecafeandroid/SaveBackup;

    const/4 v4, 0x3

    invoke-direct {v3, v1, v4}, Lcom/capcom/zombiecafeandroid/SaveBackup;-><init>(Landroid/app/Activity;I)V

    const-string v4, "Import"

    invoke-virtual {v2, v4, v3}, Landroid/app/AlertDialog$Builder;->setPositiveButton(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;

    const-string v3, "Cancel"

    const/4 v4, 0x0

    invoke-virtual {v2, v3, v4}, Landroid/app/AlertDialog$Builder;->setNegativeButton(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;

    invoke-virtual {v2}, Landroid/app/AlertDialog$Builder;->show()Landroid/app/AlertDialog;

    goto :cond_done

    :cond_check_import
    const/4 v2, 0x3

    if-ne v0, v2, :cond_done

    new-instance v2, Landroid/content/Intent;

    const-string v3, "android.intent.action.OPEN_DOCUMENT"

    invoke-direct {v2, v3}, Landroid/content/Intent;-><init>(Ljava/lang/String;)V

    const-string v3, "android.intent.category.OPENABLE"

    invoke-virtual {v2, v3}, Landroid/content/Intent;->addCategory(Ljava/lang/String;)Landroid/content/Intent;

    const-string v3, "*/*"

    invoke-virtual {v2, v3}, Landroid/content/Intent;->setType(Ljava/lang/String;)Landroid/content/Intent;

    const/16 v3, 0x7a02

    :try_start_imp
    invoke-virtual {v1, v2, v3}, Landroid/app/Activity;->startActivityForResult(Landroid/content/Intent;I)V
    :try_end_imp
    .catch Ljava/lang/Exception; {:try_start_imp .. :try_end_imp} :catch_imp

    goto :cond_done

    :catch_imp
    const-string v2, "File picker unavailable"

    invoke-static {v1, v2}, Lcom/capcom/zombiecafeandroid/SaveBackup;->toast(Landroid/content/Context;Ljava/lang/String;)V

    :cond_done
    return-void
.end method

.method public run()V
    .locals 4

    iget-object v0, p0, Lcom/capcom/zombiecafeandroid/SaveBackup;->activity:Landroid/app/Activity;

    if-eqz v0, :cond_done

    invoke-virtual {v0}, Landroid/app/Activity;->isFinishing()Z

    move-result v1

    if-nez v1, :cond_done

    new-instance v1, Landroid/app/AlertDialog$Builder;

    invoke-direct {v1, v0}, Landroid/app/AlertDialog$Builder;-><init>(Landroid/content/Context;)V

    const-string v2, "Save Data Backup"

    invoke-virtual {v1, v2}, Landroid/app/AlertDialog$Builder;->setTitle(Ljava/lang/CharSequence;)Landroid/app/AlertDialog$Builder;

    const-string v2, "Export your cafe save as a .zip file, or import an existing backup .zip file."

    invoke-virtual {v1, v2}, Landroid/app/AlertDialog$Builder;->setMessage(Ljava/lang/CharSequence;)Landroid/app/AlertDialog$Builder;

    new-instance v2, Lcom/capcom/zombiecafeandroid/SaveBackup;

    const/4 v3, 0x1

    invoke-direct {v2, v0, v3}, Lcom/capcom/zombiecafeandroid/SaveBackup;-><init>(Landroid/app/Activity;I)V

    const-string v3, "Export Save"

    invoke-virtual {v1, v3, v2}, Landroid/app/AlertDialog$Builder;->setPositiveButton(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;

    new-instance v2, Lcom/capcom/zombiecafeandroid/SaveBackup;

    const/4 v3, 0x2

    invoke-direct {v2, v0, v3}, Lcom/capcom/zombiecafeandroid/SaveBackup;-><init>(Landroid/app/Activity;I)V

    const-string v3, "Import Save"

    invoke-virtual {v1, v3, v2}, Landroid/app/AlertDialog$Builder;->setNegativeButton(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;

    const-string v2, "Cancel"

    const/4 v3, 0x0

    invoke-virtual {v1, v2, v3}, Landroid/app/AlertDialog$Builder;->setNeutralButton(Ljava/lang/CharSequence;Landroid/content/DialogInterface$OnClickListener;)Landroid/app/AlertDialog$Builder;

    invoke-virtual {v1}, Landroid/app/AlertDialog$Builder;->show()Landroid/app/AlertDialog;

    :cond_done
    return-void
.end method
