#import <QuartzCore/QuartzCore.h>
@interface Panel : UITableViewController {
    BOOL dark;
    UISwitch *toggle;
}
@end
@implementation Panel
- (void)viewDidLoad {
    [super viewDidLoad];
    self.title=@"Лаборатория";
    self.tableView.rowHeight=60;
    self.tableView.separatorStyle=UITableViewCellSeparatorStyleNone;
    toggle=[[UISwitch alloc] initWithFrame:CGRectZero];
    [toggle addTarget:self action:@selector(theme:) forControlEvents:UIControlEventValueChanged];
    self.navigationItem.rightBarButtonItem=[[[UIBarButtonItem alloc] initWithTitle:@"Тема" style:UIBarButtonItemStyleBordered target:self action:@selector(theme:)] autorelease];
    self.tableView.backgroundColor=[UIColor colorWithWhite:.94 alpha:1];
}
- (void)theme:(id)sender {
    dark=!dark;
    [toggle setOn:dark animated:YES];
    [UIView beginAnimations:nil context:NULL];
    [UIView setAnimationDuration:.22];
    self.tableView.backgroundColor=[UIColor colorWithWhite:dark?.08:.94 alpha:1];
    self.navigationController.navigationBar.barStyle=dark?UIBarStyleBlack:UIBarStyleDefault;
    [UIView commitAnimations];
    [self.tableView reloadData];
}
- (NSInteger)tableView:(UITableView *)table numberOfRowsInSection:(NSInteger)section {return 1001;}
- (UITableViewCell *)tableView:(UITableView *)table cellForRowAtIndexPath:(NSIndexPath *)path {
    UITableViewCell *cell=[table dequeueReusableCellWithIdentifier:@"card"];
    if(!cell){
        cell=[[[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:@"card"] autorelease];
        UILabel *card=[[[UILabel alloc] initWithFrame:CGRectMake(10,4,300,52)] autorelease];
        card.tag=42;
        card.layer.cornerRadius=9;
        card.clipsToBounds=YES;
        [cell.contentView addSubview:card];
    }
    UILabel *card=(UILabel *)[cell.contentView viewWithTag:42];
    card.backgroundColor=dark?[UIColor colorWithWhite:.16 alpha:1]:[UIColor whiteColor];
    card.textColor=dark?[UIColor whiteColor]:[UIColor blackColor];
    card.text=path.row?[NSString stringWithFormat:@"   Карточка %ld",(long)path.row]:@"   Тёмная тема";
    cell.accessoryView=path.row?nil:toggle;
    return cell;
}
- (void)info {
    UIAlertView *a=[[UIAlertView alloc] initWithTitle:@"О тесте" message:@"Список содержит 1000 карточек." delegate:nil cancelButtonTitle:@"Закрыть" otherButtonTitles:nil];
    [a show]; [a release];
}
- (void)tableView:(UITableView *)table didSelectRowAtIndexPath:(NSIndexPath *)path {
    [table deselectRowAtIndexPath:path animated:YES];
    if(!path.row){ [self theme:nil]; return; }
    UIViewController *detail=[[[UIViewController alloc] init] autorelease];
    detail.title=[NSString stringWithFormat:@"Карточка %ld",(long)path.row];
    detail.view.backgroundColor=table.backgroundColor;
    UIButton *button=[UIButton buttonWithType:UIButtonTypeCustom];
    button.frame=CGRectMake(20,40,280,48);
    button.layer.cornerRadius=10;
    button.backgroundColor=[UIColor colorWithRed:.1 green:.32 blue:.78 alpha:1];
    [button setTitle:@"О тесте" forState:UIControlStateNormal];
    [button addTarget:self action:@selector(info) forControlEvents:UIControlEventTouchUpInside];
    [detail.view addSubview:button];
    [self.navigationController pushViewController:detail animated:YES];
}
- (void)dealloc { [toggle release]; [super dealloc]; }
@end
